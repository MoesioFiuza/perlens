#include "NetworkCollector.hpp"

#include "collectors/CollectorCache.hpp"
#include "collectors/SampleFactory.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"

#include <sstream>
#include <vector>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

void NetworkCollector::collect(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    const auto put = [&](core::MetricSample sample) { snapshot.samples.insert_or_assign(sample.id, std::move(sample)); };

    const auto text = linuxos::read_file("/proc/net/dev", 128 * 1024);
    if (!text) {
        ++read_failures_;
        previous_.clear();
        put(make_unavailable("network.rx_bytes_per_s", "B/s", "collector.network",
                             std::string(linuxos::to_reason(text.error())), linuxos::to_status(text.error()),
                             mono, wall));
        return;
    }

    if (inventory_due(inventory_ts_, mono)) {
        kinds_.clear();
    }
    std::istringstream stream(*text);
    std::string line;
    bool incomplete = false;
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
            ++read_failures_;
            incomplete |= name != "lo";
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
        auto [kind, inserted] = kinds_.try_emplace(name, "other");
        if (inserted) {
            if (name == "lo") {
                kind->second = "loopback";
            } else if (name.starts_with("wl") || linuxos::path_exists((sys + "wireless").c_str())
                       || linuxos::path_exists((sys + "phy80211").c_str())) {
                kind->second = "wireless";
            } else if (const auto type = linuxos::read_file(sys + "type", 32)) {
                kind->second = linuxos::parse_i64(*type) == 1 ? "ethernet" : "other";
            }
        }
        view.kind = kind->second;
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

        snapshot.network.push_back(std::move(view));
    }

    std::erase_if(previous_, [mono](const auto& item) { return item.second.rx_bytes.ts != mono; });

    // A reference for one direction (or for loopback) cannot validate another.
    const auto total = [&](const char* id, const char* unit, double core::NetworkInterfaceView::*field) {
        if (incomplete) {
            put(make_unavailable(id, unit, "collector.network", "Leitura de interfaces incompleta",
                                 core::MetricStatus::Error, mono, wall));
            return;
        }
        double sum = 0;
        bool seen = false;
        for (const auto& iface : snapshot.network) {
            if (iface.name == "lo") continue;
            if (iface.*field < 0) {
                put(make_unavailable(id, unit, "collector.network", "Aguardando amostra de referência",
                                     core::MetricStatus::Unavailable, mono, wall));
                return;
            }
            sum += iface.*field;
            seen = true;
        }
        if (seen) put(make_sample(id, sum, unit, "collector.network", mono, wall));
        else put(make_unavailable(id, unit, "collector.network", "Sem interface além de loopback",
                                  core::MetricStatus::Unavailable, mono, wall));
    };
    total("network.rx_bytes_per_s", "B/s", &core::NetworkInterfaceView::rx_bytes_per_s);
    total("network.tx_bytes_per_s", "B/s", &core::NetworkInterfaceView::tx_bytes_per_s);
    total("network.rx_packets_per_s", "/s", &core::NetworkInterfaceView::rx_packets_per_s);
    total("network.tx_packets_per_s", "/s", &core::NetworkInterfaceView::tx_packets_per_s);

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
                    if (!(vs >> value)) {
                        ++read_failures_;
                        break;
                    }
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
