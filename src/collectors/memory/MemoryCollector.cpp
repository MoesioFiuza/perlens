#include "MemoryCollector.hpp"

#include "collectors/CollectorCache.hpp"
#include "collectors/SampleFactory.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/Pressure.hpp"
#include "platform/linux/ReadFile.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_map>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

void MemoryCollector::emit_cached(core::TelemetrySnapshot& snapshot) {
    replay_samples(snapshot, last_samples_);
}

void MemoryCollector::collect(core::TelemetrySnapshot& snapshot) {
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    last_samples_.clear();
    const auto put = [&](core::MetricSample sample) {
        last_samples_.push_back(sample);
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    };
    read_failures_ = 0;

    const auto text = linuxos::read_file("/proc/meminfo", 64 * 1024);
    if (!text) {
        ++read_failures_;
        put(make_unavailable("memory.used_ratio", "%", "collector.memory",
                             std::string(linuxos::to_reason(text.error())), linuxos::to_status(text.error()),
                             mono, wall));
        return;
    }

    std::unordered_map<std::string, std::uint64_t> kv;
    std::istringstream stream(*text);
    std::string line;
    while (std::getline(stream, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const auto key = std::string(linuxos::trim(std::string_view(line).substr(0, colon)));
        const auto value = linuxos::parse_u64(line.substr(colon + 1));
        if (value) {
            kv[key] = *value; // kB
        }
    }

    const auto kb = [&](const char* key) -> std::optional<std::uint64_t> {
        const auto it = kv.find(key);
        if (it == kv.end()) {
            return std::nullopt;
        }
        return it->second;
    };
    const auto field = [&](const char* id, const char* key) {
        if (const auto v = kb(key))
            put(make_sample(id, static_cast<double>(*v) * 1024.0, "B", "collector.memory", mono, wall));
        else
            put(make_unavailable(id, "B", "collector.memory", std::string(key) + " ausente",
                                 core::MetricStatus::Unavailable, mono, wall));
    };

    const auto total = kb("MemTotal");
    if (!total || *total == 0) {
        ++read_failures_;
        put(make_unavailable("memory.used_ratio", "%", "collector.memory", "MemTotal ausente",
                             core::MetricStatus::Error, mono, wall));
        return;
    }
    const double total_b = static_cast<double>(*total) * 1024.0;
    put(make_sample("memory.total_bytes", total_b, "B", "collector.memory", mono, wall));
    field("memory.free_bytes", "MemFree");
    field("memory.buffers_bytes", "Buffers");
    field("memory.cache_bytes", "Cached");
    field("memory.shared_bytes", "Shmem");
    field("memory.anon_bytes", "AnonPages");
    field("memory.slab_bytes", "Slab");
    field("memory.sreclaimable_bytes", "SReclaimable");
    field("memory.sunreclaim_bytes", "SUnreclaim");
    field("memory.dirty_bytes", "Dirty");
    field("memory.writeback_bytes", "Writeback");
    if (kb("HugePages_Total")) {
        const auto huge = kb("HugePages_Total").value_or(0);
        const auto free = kb("HugePages_Free").value_or(0);
        const auto size = kb("Hugepagesize").value_or(0);
        put(make_sample("memory.hugepages.total", static_cast<double>(huge), "", "collector.memory", mono,
                        wall));
        put(make_sample("memory.hugepages.free", static_cast<double>(free), "", "collector.memory", mono,
                        wall));
        put(make_sample("memory.hugepages.size_bytes", static_cast<double>(size) * 1024.0, "B",
                        "collector.memory", mono, wall));
    }

    std::optional<double> used_b;
    if (const auto available = kb("MemAvailable")) {
        used_b = total_b - static_cast<double>(*available) * 1024.0;
        put(make_sample("memory.available_bytes", static_cast<double>(*available) * 1024.0, "B",
                        "collector.memory", mono, wall));
    } else {
        const auto free = kb("MemFree"), buffers = kb("Buffers"), cached = kb("Cached");
        if (free && buffers && cached)
            used_b = total_b - (static_cast<double>(*free) + *buffers + *cached) * 1024.0;
        put(make_unavailable("memory.available_bytes", "B", "collector.memory",
                             "MemAvailable não exposto pelo kernel", core::MetricStatus::Unsupported, mono,
                             wall));
    }
    if (used_b && *used_b >= 0 && *used_b <= total_b) {
        put(make_sample("memory.used_bytes", *used_b, "B", "collector.memory", mono, wall));
        put(make_sample("memory.used_ratio", 100.0 * *used_b / total_b, "%", "collector.memory", mono, wall));
    } else {
        put(make_unavailable("memory.used_bytes", "B", "collector.memory", "Leitura de RAM incompleta",
                             core::MetricStatus::Unavailable, mono, wall));
        put(make_unavailable("memory.used_ratio", "%", "collector.memory", "Leitura de RAM incompleta",
                             core::MetricStatus::Unavailable, mono, wall));
    }

    const auto swap_total = kb("SwapTotal"), swap_free = kb("SwapFree");
    field("memory.swap_total_bytes", "SwapTotal");
    if (swap_total && *swap_total == 0) {
        put(make_unavailable("memory.swap_ratio", "%", "collector.memory", "Sistema sem swap",
                             core::MetricStatus::Unsupported, mono, wall));
    } else if (!swap_total || !swap_free || *swap_free > *swap_total) {
        put(make_unavailable("memory.swap_ratio", "%", "collector.memory", "Leitura de swap incompleta",
                             core::MetricStatus::Unavailable, mono, wall));
        put(make_unavailable("memory.swap_used_bytes", "B", "collector.memory", "Leitura de swap incompleta",
                             core::MetricStatus::Unavailable, mono, wall));
    } else {
        const double swap_used = static_cast<double>(*swap_total - *swap_free) * 1024.0;
        put(make_sample("memory.swap_used_bytes", swap_used, "B", "collector.memory", mono, wall));
        put(make_sample("memory.swap_ratio", 100.0 * swap_used / (static_cast<double>(*swap_total) * 1024.0),
                        "%", "collector.memory", mono, wall));
    }

    if (const auto vmstat = linuxos::read_file("/proc/vmstat", 256 * 1024)) {
        std::istringstream vs(*vmstat);
        std::string key;
        std::uint64_t value = 0;
        linuxos::CounterSample in, out, faults, majors;
        while (vs >> key >> value) {
            if (key == "pswpin") {
                in = {value, mono, true};
            } else if (key == "pswpout") {
                out = {value, mono, true};
            } else if (key == "pgfault") {
                faults = {value, mono, true};
            } else if (key == "pgmajfault") {
                majors = {value, mono, true};
            }
        }
        if (const auto rate = platform::linuxos::rate_per_second(swap_in_, in)) {
            put(make_sample("memory.swap_in_per_s", *rate, "/s", "collector.memory", mono, wall));
        } else {
            put(make_unavailable("memory.swap_in_per_s", "/s", "collector.memory",
                                 "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono,
                                 wall));
        }
        if (const auto rate = platform::linuxos::rate_per_second(swap_out_, out)) {
            put(make_sample("memory.swap_out_per_s", *rate, "/s", "collector.memory", mono, wall));
        } else {
            put(make_unavailable("memory.swap_out_per_s", "/s", "collector.memory",
                                 "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono,
                                 wall));
        }
        swap_in_ = in;
        swap_out_ = out;
        if (const auto rate = linuxos::rate_per_second(pgfault_, faults)) {
            put(make_sample("memory.faults.min_per_s", *rate, "/s", "collector.memory", mono, wall));
        } else {
            put(make_unavailable("memory.faults.min_per_s", "/s", "collector.memory",
                                 "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono,
                                 wall));
        }
        if (const auto rate = linuxos::rate_per_second(pgmajfault_, majors)) {
            put(make_sample("memory.faults.maj_per_s", *rate, "/s", "collector.memory", mono, wall));
        } else {
            put(make_unavailable("memory.faults.maj_per_s", "/s", "collector.memory",
                                 "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono,
                                 wall));
        }
        pgfault_ = faults;
        pgmajfault_ = majors;
    } else {
        ++read_failures_;
    }

    if (const auto pressure = linuxos::read_file("/proc/pressure/memory", 4096)) {
        const auto psi = linuxos::parse_pressure(*pressure);
        if (psi.some) {
            put(make_sample("memory.pressure.some.avg10", psi.some_avg10, "%", "collector.memory", mono, wall));
        }
        if (psi.full) {
            put(make_sample("memory.pressure.full.avg10", psi.full_avg10, "%", "collector.memory", mono, wall));
        }
    } else {
        ++read_failures_;
        put(make_unavailable("memory.pressure.some.avg10", "%", "collector.memory",
                             "PSI de memória não disponível", linuxos::to_status(pressure.error()), mono,
                             wall));
    }

    double zram_total = 0;
    double zram_used = 0;
    if (inventory_due(inventory_ts_, mono)) {
        zram_devices_.clear();
        for (const auto& name : linuxos::list_directory("/sys/block")) {
            if (name.starts_with("zram")) {
                zram_devices_.push_back(name);
            }
        }
    }
    bool complete = true;
    for (const auto& name : zram_devices_) {
        if (const auto size = linuxos::read_file("/sys/block/" + name + "/disksize", 64)) {
            if (const auto bytes = linuxos::parse_u64(*size)) {
                zram_total += static_cast<double>(*bytes);
            } else {
                ++read_failures_;
                complete = false;
            }
        } else {
            ++read_failures_;
            complete = false;
        }
        if (const auto mm = linuxos::read_file("/sys/block/" + name + "/mm_stat", 256)) {
            std::istringstream ms(*mm);
            std::uint64_t orig = 0;
            if (ms >> orig) {
                zram_used += static_cast<double>(orig);
            } else {
                ++read_failures_;
                complete = false;
            }
        } else {
            ++read_failures_;
            complete = false;
        }
    }
    if (!complete) {
        put(make_unavailable("memory.zram.total_bytes", "B", "collector.memory", "Leitura de zram incompleta",
                             core::MetricStatus::Unavailable, mono, wall));
    } else if (!zram_devices_.empty()) {
        put(make_sample("memory.zram.total_bytes", zram_total, "B", "collector.memory", mono, wall));
        put(make_sample("memory.zram.stored_bytes", zram_used, "B", "collector.memory", mono, wall));
    } else {
        put(make_unavailable("memory.zram.total_bytes", "B", "collector.memory", "Nenhum zram enumerado",
                             core::MetricStatus::Unsupported, mono, wall));
    }

    if (const auto enabled = linuxos::read_file("/sys/module/zswap/parameters/enabled", 16)) {
        const auto on = linuxos::trim(*enabled);
        if (on == "Y" || on == "1" || on == "y") {
            put(make_sample("memory.zswap.enabled", 1, "", "collector.memory", mono, wall));
        } else {
            put(make_unavailable("memory.zswap.enabled", "", "collector.memory", "zswap desativado",
                                 core::MetricStatus::Unsupported, mono, wall));
        }
    } else {
        put(make_unavailable("memory.zswap.enabled", "", "collector.memory", "módulo zswap ausente",
                             core::MetricStatus::Unsupported, mono, wall));
    }
}

} // namespace perflens::collectors
