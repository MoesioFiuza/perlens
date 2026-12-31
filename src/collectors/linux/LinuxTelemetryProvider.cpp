#include "LinuxTelemetryProvider.hpp"

#include "collectors/CollectorCache.hpp"
#include "collectors/SampleFactory.hpp"
#include "collectors/processes/ProcStat.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"

#include <unistd.h>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;
using namespace std::chrono_literals;

namespace {

void stash_source(const core::TelemetrySnapshot& snapshot, std::vector<core::MetricSample>& cache,
                  std::string_view source) {
    cache.clear();
    for (const auto& [id, sample] : snapshot.samples) {
        if (sample.source == source) {
            cache.push_back(sample);
        }
    }
}

std::optional<std::uint64_t> self_counter(const char* path, std::string_view key) {
    const auto text = linuxos::read_file(path, 8192);
    return text ? proc::counter(*text, key) : std::nullopt;
}

} // namespace

void LinuxTelemetryProvider::set_graphic_profile(bool enabled) {
    requested_graphic_.store(enabled, std::memory_order_relaxed);
}

void LinuxTelemetryProvider::set_monitored_processes(std::vector<std::pair<std::uint32_t, std::uint64_t>> monitored) {
    if (processes_.set_monitored_processes(std::move(monitored))) {
        clocks_.erase("processes");
    }
}

core::CollectorCapabilities LinuxTelemetryProvider::capabilities() const {
    core::CollectorCapabilities caps;
    caps.provider_id = "linux";
    caps.provider_label = "Coletores Linux (procfs/sysfs/hwmon)";
    caps.demonstration = false;
    caps.read_only = true;
    caps.requires_privileges = false;
    caps.implemented_groups = {"cpu", "gpu", "memory", "storage", "network", "processes", "sensors", "system"};
    return caps;
}

core::TelemetrySnapshot LinuxTelemetryProvider::collect() {
    const auto t0 = std::chrono::steady_clock::now();
    const bool requested = graphic_profile();
    const bool changed = requested != graphic_;
    graphic_ = requested;
    core::TelemetrySnapshot snapshot;
    snapshot.capabilities = capabilities();
    snapshot.collection_state = "live";
    snapshot.collection_detail = graphic_ ? "Somente leitura · perfil gráfico" : "Somente leitura";
    snapshot.interval = graphic_ ? 250ms : 1000ms;

    // Schedule against one cycle start, but timestamp each group at its own read.
    auto timed = [&](std::string_view id, std::chrono::milliseconds period, auto&& read) {
        auto& clock = clocks_[id];
        auto& timing = snapshot.stats.collectors.emplace_back();
        timing.id = id;
        timing.ran = clock.cycle == std::chrono::steady_clock::time_point{} || t0 - clock.cycle + 20ms >= period;
        if (timing.ran) {
            clock = {t0, std::chrono::steady_clock::now(), std::chrono::system_clock::now()};
            snapshot.monotonic_ts = clock.mono;
            snapshot.wall_ts = clock.wall;
            timing.read_failures = read();
            timing.duration_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - clock.mono).count();
        }
        timing.monotonic_ts = clock.mono;
        timing.wall_ts = clock.wall;
        return timing.ran;
    };

    const auto fast = graphic_ && !changed ? 250ms : 0ms;
    const auto memory_period = graphic_ && !changed ? 500ms : 0ms;
    const auto thermal = changed ? 0ms : (graphic_ ? 1000ms : 2000ms);
    if (!timed("cpu", fast, [&] {
            cpu_.collect(snapshot);
            cpu_.collect_energy(snapshot);
            if (graphic_) {
                stash_source(snapshot, last_cpu_, "collector.cpu");
            }
            return cpu_.last_read_failures();
        })) {
        replay_samples(snapshot, last_cpu_);
        cpu_.emit_inventory(snapshot);
    }
    auto group = [&](std::string_view id, std::chrono::milliseconds period, auto& collector,
                     auto acquire, auto replay) {
        if (!timed(id, period, [&] {
                (collector.*acquire)(snapshot);
                return collector.last_read_failures();
            })) {
            (collector.*replay)(snapshot);
        }
    };
    group("cpu.policy", 5s, cpu_, &CpuCollector::collect_policy, &CpuCollector::emit_cached_policy);
    group("gpu", fast, gpu_, &GpuCollector::collect, &GpuCollector::replay_util);
    group("vram", memory_period, gpu_, &GpuCollector::collect_memory, &GpuCollector::replay_memory);
    group("gpu.thermal", thermal, gpu_, &GpuCollector::collect_thermal, &GpuCollector::replay_thermal);
    group("gpu.link", 10s, gpu_, &GpuCollector::collect_link, &GpuCollector::replay_link);
    group("memory", memory_period, memory_, &MemoryCollector::collect, &MemoryCollector::emit_cached);

    auto views = [&](std::string_view id, std::chrono::milliseconds period, auto& collector, auto& rows,
                     auto& cached, std::vector<core::MetricSample>* samples = nullptr) {
        const bool ran = timed(id, period, [&] {
            collector.collect(snapshot);
            return collector.last_read_failures();
        });
        if (!ran) {
            rows = cached;
            if (samples) {
                replay_samples(snapshot, *samples);
            }
        } else if (!samples || graphic_) {
            cached = rows;
            if (samples) {
                stash_source(snapshot, *samples, "collector." + std::string(id));
            }
        }
        return ran;
    };
    views("storage", fast, storage_, snapshot.storage, last_disks_, &last_storage_);
    views("network", graphic_ && !changed ? 1000ms : 0ms, network_, snapshot.network, last_interfaces_, &last_network_);
    views("sensors", thermal, sensors_, snapshot.sensors, last_sensors_);

    timed("inventory", 30s, [&] {
        char host[256]{};
        if (::gethostname(host, sizeof(host) - 1) != 0) {
            return 1;
        }
        hostname_ = host;
        return 0;
    });
    snapshot.topology.root.label = hostname_.empty() ? "Máquina" : hostname_;
    timed("system", 0ms, [&] {
        const auto text = linuxos::read_file("/proc/uptime", 64);
        const auto seconds = text ? linuxos::parse_f64(*text) : std::nullopt;
        if (!seconds) {
            snapshot.samples.insert_or_assign("system.uptime_seconds",
                make_unavailable("system.uptime_seconds", "s", "collector.system", "Tempo de atividade indisponível",
                                 text ? core::MetricStatus::Error : linuxos::to_status(text.error()),
                                 snapshot.monotonic_ts, snapshot.wall_ts));
            return 1;
        }
        snapshot.samples.insert_or_assign("system.uptime_seconds",
            make_sample("system.uptime_seconds", *seconds, "s", "collector.system",
                        snapshot.monotonic_ts, snapshot.wall_ts));
        return 0;
    });
    if (!views("processes", 2s, processes_, snapshot.processes, last_processes_)) {
        for (auto& process : snapshot.processes) {
            process.reused = true;
            process.metadata_reused = true;
        }
    }

    timed("self", 0ms, [&] { return collect_self(snapshot); });
    timed("self.threads", 2s, [&] { return collect_threads(snapshot.monotonic_ts); });
    snapshot.stats.threads = last_threads_;
    timed("self.pss", 5s, [&] {
        pss_kb_ = self_counter("/proc/self/smaps_rollup", "Pss:");
        return pss_kb_ ? 0 : 1;
    });
    if (pss_kb_) {
        snapshot.stats.self_pss_bytes = static_cast<double>(*pss_kb_) * 1024.0;
        snapshot.stats.self_pss_available = true;
    }

    snapshot.monotonic_ts = std::chrono::steady_clock::now();
    snapshot.wall_ts = std::chrono::system_clock::now();
    snapshot.stats.total_duration_ms = std::chrono::duration<double, std::milli>(snapshot.monotonic_ts - t0).count();
    return snapshot;
}

int LinuxTelemetryProvider::collect_self(core::TelemetrySnapshot& snapshot) {
    int failures = 0;
    auto& stats = snapshot.stats;
    const auto text = linuxos::read_file("/proc/self/stat", 4096);
    const auto stat = text ? proc::parse_stat(*text) : std::nullopt;
    if (stat && stat->ticks) {
        const linuxos::CounterSample current{*stat->ticks, snapshot.monotonic_ts, true};
        if (const auto percent = proc::cpu_percent(self_ticks_, current)) {
            stats.self_cpu_percent = *percent;
            stats.self_cpu_available = true;
        }
        self_ticks_ = current;
    } else {
        ++failures;
    }
    if (const auto kb = self_counter("/proc/self/status", "VmRSS:")) {
        stats.self_rss_bytes = static_cast<double>(*kb) * 1024.0;
        stats.self_rss_available = true;
    } else {
        ++failures;
    }
    if (const auto bytes = self_counter("/proc/self/io", "write_bytes:")) {
        const linuxos::CounterSample current{*bytes, snapshot.monotonic_ts, true};
        stats.self_write_bytes = static_cast<double>(*bytes);
        stats.self_write_available = true;
        stats.self_write_bytes_per_s = linuxos::rate_per_second(io_write_, current).value_or(-1.0);
        io_write_ = current;
    } else {
        ++failures;
    }
    return failures;
}

int LinuxTelemetryProvider::collect_threads(std::chrono::steady_clock::time_point now) {
    last_threads_.clear();
    decltype(thread_ticks_) next;
    const auto tasks = linuxos::list_directory("/proc/self/task");
    int failures = tasks.empty() ? 1 : 0;
    for (const auto& name : tasks) {
        const auto tid = proc::integer<std::uint32_t>(name);
        if (!tid || *tid == 0) {
            continue;
        }
        const auto text = linuxos::read_file("/proc/self/task/" + name + "/stat", 4096);
        const auto stat = text ? proc::parse_stat(*text) : std::nullopt;
        if (!stat || !stat->ticks || static_cast<std::uint32_t>(stat->pid) != *tid) {
            ++failures;
            continue;
        }
        const linuxos::CounterSample current{*stat->ticks, now, true};
        const auto prev = thread_ticks_.find(*tid);
        if (prev != thread_ticks_.end() && prev->second.starttime == stat->starttime) {
            if (const auto percent = proc::cpu_percent(prev->second.cpu, current)) {
                last_threads_.push_back({stat->name.empty() ? name : std::string(stat->name), *tid, *percent});
            }
        }
        next.emplace(*tid, TaskSample{stat->starttime, current});
    }
    thread_ticks_ = std::move(next);
    return failures;
}

} // namespace perflens::collectors
