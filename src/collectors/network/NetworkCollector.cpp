#include "NetworkCollector.hpp"

#include "collectors/SampleFactory.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"

#include <sstream>
#include <vector>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

void NetworkCollector::collect(core::TelemetrySnapshot& snapshot) {
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    const auto put = [&](core::MetricSample sample) { snapshot.samples.insert_or_assign(sample.id, std::move(sample)); };

    const auto text = linuxos::read_file("/proc/net/dev", 128 * 1024);
    if (!text) {
        put(make_unavailable("network.rx_bytes_per_s", "B/s", "collector.network",
                             std::string(linuxos::to_reason(text.error())), linuxos::to_status(text.error()),
                             mono, wall));
        return;
    }

    double agg_rx = 0;
    double agg_tx = 0;
    bool have_rate = false;

    std::istringstream stream(*text);
    std::string line;
    while (std::getline(stream, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const auto name = std::string(linuxos::trim(std::string_view(line).substr(0, colon)));
        if (name.empty()) {
            continue;
        }
        std::istringstream ls(line.substr(colon + 1));
        std::uint64_t rx_bytes = 0, rx_packets = 0, rx_errs = 0, rx_drop = 0, rx_fifo = 0, rx_frame = 0,
            rx_compressed = 0, rx_multicast = 0;
        std::uint64_t tx_bytes = 0, tx_packets = 0, tx_errs = 0, tx_drop = 0;
        if (!(ls >> rx_bytes >> rx_packets >> rx_errs >> rx_drop >> rx_fifo >> rx_frame >> rx_compressed
              >> rx_multicast >> tx_bytes >> tx_packets >> tx_errs >> tx_drop)) {
            continue;
        }

        core::NetworkInterfaceView view;
        view.id = name;
        view.name = name;
        view.rx_errors = static_cast<double>(rx_errs);
        view.tx_errors = static_cast<double>(tx_errs);
        view.rx_dropped = static_cast<double>(rx_drop);
        view.tx_dropped = static_cast<double>(tx_drop);
        view.operstate = "unknown";
        const auto sys = "/sys/class/net/" + name + "/";
        if (const auto state = linuxos::read_file(sys + "operstate", 32)) {
            view.operstate = std::string(linuxos::trim(*state));
        }
        const bool wireless = linuxos::path_exists((sys + "wireless").c_str())
            || linuxos::path_exists((sys + "phy80211").c_str()) || name.rfind("wl", 0) == 0
            || name.rfind("wlan", 0) == 0;
        if (name == "lo" || name.rfind("lo", 0) == 0) {
            view.kind = "loopback";
        } else if (wireless) {
            view.kind = "wireless";
        } else if (const auto type = linuxos::read_file(sys + "type", 32)) {
            const auto t = linuxos::parse_i64(*type).value_or(-1);
            view.kind = (t == 1) ? "ethernet" : "other";
        } else {
            view.kind = "other";
        }
        if (const auto speed = linuxos::read_file(sys + "speed", 32)) {
            view.speed_mbps = linuxos::parse_f64(*speed).value_or(-1);
        }
        if (const auto mtu = linuxos::read_file(sys + "mtu", 32)) {
            view.mtu = static_cast<int>(linuxos::parse_i64(*mtu).value_or(-1));
        }

        IfaceCounters current;
        current.rx_bytes = {rx_bytes, mono, true};
        current.tx_bytes = {tx_bytes, mono, true};
        current.rx_packets = {rx_packets, mono, true};
        current.tx_packets = {tx_packets, mono, true};
        current.rx_errors = {rx_errs, mono, true};
        current.tx_errors = {tx_errs, mono, true};
        current.rx_dropped = {rx_drop, mono, true};
        current.tx_dropped = {tx_drop, mono, true};
        auto& prev = previous_[name];
        if (const auto rate = linuxos::rate_per_second(prev.rx_bytes, current.rx_bytes)) {
            view.rx_bytes_per_s = *rate;
            have_rate = true;
        }
        if (const auto rate = linuxos::rate_per_second(prev.tx_bytes, current.tx_bytes)) {
            view.tx_bytes_per_s = *rate;
        }
        if (const auto rate = linuxos::rate_per_second(prev.rx_packets, current.rx_packets)) {
            view.rx_packets_per_s = *rate;
        }
        if (const auto rate = linuxos::rate_per_second(prev.tx_packets, current.tx_packets)) {
            view.tx_packets_per_s = *rate;
        }
        if (const auto rate = linuxos::rate_per_second(prev.rx_errors, current.rx_errors)) {
            view.rx_errors_per_s = *rate;
        }
        if (const auto rate = linuxos::rate_per_second(prev.tx_errors, current.tx_errors)) {
            view.tx_errors_per_s = *rate;
        }
        if (const auto rate = linuxos::rate_per_second(prev.rx_dropped, current.rx_dropped)) {
            view.rx_dropped_per_s = *rate;
        }
        if (const auto rate = linuxos::rate_per_second(prev.tx_dropped, current.tx_dropped)) {
            view.tx_dropped_per_s = *rate;
        }
        prev = current;
        view.status = core::MetricStatus::Available;

        if (name != "lo") {
            agg_rx += view.rx_bytes_per_s;
            agg_tx += view.tx_bytes_per_s;
        }
        snapshot.network.push_back(std::move(view));
    }

    if (have_rate) {
        put(make_sample("network.rx_bytes_per_s", agg_rx, "B/s", "collector.network", mono, wall));
        put(make_sample("network.tx_bytes_per_s", agg_tx, "B/s", "collector.network", mono, wall));
    } else {
        put(make_unavailable("network.rx_bytes_per_s", "B/s", "collector.network",
                             "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono, wall));
        put(make_unavailable("network.tx_bytes_per_s", "B/s", "collector.network",
                             "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono, wall));
    }

    double agg_rxp = 0;
    double agg_txp = 0;
    for (const auto& iface : snapshot.network) {
        if (iface.name == "lo") {
            continue;
        }
        agg_rxp += iface.rx_packets_per_s;
        agg_txp += iface.tx_packets_per_s;
    }
    if (have_rate) {
        put(make_sample("network.rx_packets_per_s", agg_rxp, "/s", "collector.network", mono, wall));
        put(make_sample("network.tx_packets_per_s", agg_txp, "/s", "collector.network", mono, wall));
    }

    if (const auto snmp = linuxos::read_file("/proc/net/snmp", 64 * 1024)) {
        std::istringstream ss(*snmp);
        std::string line;
        std::string header;
        while (std::getline(ss, line)) {
            if (line.rfind("Tcp:", 0) == 0) {
                if (header.empty()) {
                    header = line;
                    continue;
                }
                std::vector<std::string> keys;
                std::istringstream hs(header.substr(4));
                std::string k;
                while (hs >> k) {
                    keys.push_back(k);
                }
                std::istringstream vs(line.substr(4));
                for (const auto& key : keys) {
                    std::uint64_t value = 0;
                    vs >> value;
                    if (key == "RetransSegs") {
                        linuxos::CounterSample now{value, mono, true};
                        if (const auto rate = linuxos::rate_per_second(tcp_retrans_, now)) {
                            put(make_sample("network.tcp.retrans_per_s", *rate, "/s", "collector.network",
                                            mono, wall));
                        } else {
                            put(make_unavailable("network.tcp.retrans_per_s", "/s", "collector.network",
                                                 "Aguardando amostra de referência",
                                                 core::MetricStatus::Unavailable, mono, wall));
                        }
                        tcp_retrans_ = now;
                    } else if (key == "CurrEstab") {
                        put(make_sample("network.tcp.established", static_cast<double>(value), "",
                                        "collector.network", mono, wall));
                    }
                }
                break;
            }
        }
    }

    if (const auto sock = linuxos::read_file("/proc/net/sockstat", 4096)) {
        const auto pos = sock->find("TCP: inuse ");
        if (pos != std::string::npos) {
            if (const auto n = linuxos::parse_u64(sock->substr(pos + 11))) {
                put(make_sample("network.sockets.tcp_inuse", static_cast<double>(*n), "", "collector.network",
                                mono, wall));
            }
        }
    }
}

} // namespace perflens::collectors
