#include "LinuxTelemetryProvider.hpp"

#include "collectors/SampleFactory.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"
#include "platform/linux/SystemIdentity.hpp"

#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <unistd.h>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

namespace {

void replay_samples(core::TelemetrySnapshot& snapshot, const std::vector<core::MetricSample>& cached) {
    for (auto sample : cached) {
        sample.freshness = core::ObservationFreshness::Reused;
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    }
}

void stash_source(const core::TelemetrySnapshot& snapshot, std::vector<core::MetricSample>& cache,
                  std::string_view source) {
    cache.clear();
    for (const auto& [id, sample] : snapshot.samples) {
        if (sample.source == source) {
            cache.push_back(sample);
        }
        (void)id;
    }
}

} // namespace

void LinuxTelemetryProvider::set_graphic_profile(bool enabled) {
    if (graphic_ == enabled) {
        return;
    }
    graphic_ = enabled;
    last_cpu_ts_ = {};
    last_gpu_ts_ = {};
    last_vram_ts_ = {};
    last_thermal_ts_ = {};
    last_memory_ts_ = {};
    last_storage_ts_ = {};
    last_network_ts_ = {};
    last_sensors_ts_ = {};
    last_processes_ts_ = {};
    last_policy_ts_ = {};
    last_link_ts_ = {};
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

bool LinuxTelemetryProvider::due(const std::chrono::steady_clock::time_point& last, std::chrono::milliseconds period,
                                 std::chrono::steady_clock::time_point now) const {
    if (last.time_since_epoch().count() == 0 || now - last + std::chrono::milliseconds{20} >= period) {
        return true;
    }
    return false;
}

core::TelemetrySnapshot LinuxTelemetryProvider::collect() {
    ++tick_;
    const auto t0 = std::chrono::steady_clock::now();
    core::TelemetrySnapshot snapshot;
    snapshot.monotonic_ts = t0;
    snapshot.wall_ts = std::chrono::system_clock::now();
    snapshot.capabilities = capabilities();
    snapshot.collection_state = "live";
    snapshot.collection_detail = graphic_ ? "Somente leitura · perfil gráfico" : "Somente leitura";
    snapshot.interval = graphic_ ? std::chrono::milliseconds{250} : std::chrono::milliseconds{1000};

    auto timed = [&](const char* id, bool run, auto&& fn, int failures = 0) {
        core::CollectorTiming timing;
        timing.id = id;
        timing.ran = run;
        if (!run) {
            snapshot.stats.collectors.push_back(timing);
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        fn();
        timing.duration_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        timing.read_failures = failures;
        snapshot.stats.collectors.push_back(timing);
    };

    const bool cpu_due = !graphic_ || due(last_cpu_ts_, std::chrono::milliseconds{250}, t0);
    const bool gpu_due = !graphic_ || due(last_gpu_ts_, std::chrono::milliseconds{250}, t0);
    const bool storage_due = !graphic_ || due(last_storage_ts_, std::chrono::milliseconds{250}, t0);
    const bool memory_due = !graphic_ || due(last_memory_ts_, std::chrono::milliseconds{500}, t0);
    const bool vram_due = !graphic_ || due(last_vram_ts_, std::chrono::milliseconds{500}, t0);
    const bool thermal_due = !graphic_ || due(last_thermal_ts_, std::chrono::milliseconds{1000}, t0);
    const bool network_due = !graphic_ || due(last_network_ts_, std::chrono::milliseconds{1000}, t0);
    const bool sensors_due =
        graphic_ ? due(last_sensors_ts_, std::chrono::milliseconds{1000}, t0) : (tick_ == 1 || tick_ % 2 == 0);
    const bool processes_due =
        graphic_ ? due(last_processes_ts_, std::chrono::milliseconds{2000}, t0) : (tick_ == 1 || tick_ % 2 == 0);
    const bool policy_due =
        graphic_ ? due(last_policy_ts_, std::chrono::milliseconds{5000}, t0) : (tick_ == 1 || tick_ % 5 == 0);
    const bool link_due =
        graphic_ ? due(last_link_ts_, std::chrono::milliseconds{10000}, t0) : (tick_ == 1 || tick_ % 10 == 0);

    timed("cpu", cpu_due, [&] {
        cpu_.collect(snapshot);
        cpu_.collect_energy(snapshot);
        if (policy_due) {
            cpu_.collect_policy(snapshot);
            last_policy_ts_ = t0;
        } else {
            cpu_.emit_cached_policy(snapshot);
        }
        stash_source(snapshot, last_cpu_, "collector.cpu");
        last_cpu_ts_ = t0;
    }, cpu_.last_read_failures());
    if (!cpu_due) {
        replay_samples(snapshot, last_cpu_);
    }

    timed("gpu", gpu_due, [&] {
        gpu_.collect(snapshot);
        last_gpu_ts_ = t0;
    }, gpu_.last_read_failures());
    if (!gpu_due) {
        gpu_.replay_util(snapshot);
    }

    timed("vram", vram_due, [&] {
        gpu_.collect_memory(snapshot);
        last_vram_ts_ = t0;
    }, gpu_.last_read_failures());
    if (!vram_due) {
        gpu_.replay_memory(snapshot);
    }

    timed("gpu.thermal", thermal_due, [&] {
        gpu_.collect_thermal(snapshot);
        last_thermal_ts_ = t0;
    }, gpu_.last_read_failures());
    if (!thermal_due) {
        gpu_.replay_thermal(snapshot);
    }

    timed("gpu.link", link_due, [&] {
        gpu_.collect_link(snapshot);
        last_link_ts_ = t0;
    }, gpu_.last_read_failures());
    if (!link_due) {
        gpu_.replay_link(snapshot);
    }

    timed("memory", memory_due, [&] {
        memory_.collect(snapshot);
        last_memory_ts_ = t0;
    }, memory_.last_read_failures());
    if (!memory_due) {
        memory_.emit_cached(snapshot);
    }

    timed("storage", storage_due, [&] {
        storage_.collect(snapshot);
        stash_source(snapshot, last_storage_, "collector.storage");
        last_storage_ts_ = t0;
    }, storage_.last_read_failures());
    if (!storage_due) {
        replay_samples(snapshot, last_storage_);
    }

    timed("network", network_due, [&] {
        network_.collect(snapshot);
        stash_source(snapshot, last_network_, "collector.network");
        last_network_ts_ = t0;
    }, network_.last_read_failures());
    if (!network_due) {
        replay_samples(snapshot, last_network_);
    }

    if (sensors_due) {
        timed("sensors", true, [&] {
            sensors_.collect(snapshot);
            last_sensors_ = snapshot.sensors;
            last_sensors_ts_ = t0;
        });
    } else {
        timed("sensors", false, [&] {});
        snapshot.sensors = last_sensors_;
    }

    if (processes_due) {
        timed("processes", true, [&] {
            processes_.collect(snapshot);
            last_processes_ = snapshot.processes;
            last_processes_ts_ = t0;
        }, processes_.last_read_failures());
    } else {
        timed("processes", false, [&] {});
        snapshot.processes = last_processes_;
    }

    const auto identity = platform::linuxos::read_system_identity();
    snapshot.topology.root.label = identity.hostname.empty() ? "Máquina" : identity.hostname;

    if (const auto uptime = platform::linuxos::read_file("/proc/uptime", 64)) {
        if (const auto seconds = platform::linuxos::parse_f64(*uptime)) {
            snapshot.samples.insert_or_assign(
                "system.uptime_seconds",
                make_sample("system.uptime_seconds", *seconds, "s", "collector.system", snapshot.monotonic_ts,
                            snapshot.wall_ts));
        }
    }

    if (clk_tck_ <= 0) {
        clk_tck_ = ::sysconf(_SC_CLK_TCK);
        if (clk_tck_ <= 0) {
            clk_tck_ = 100;
        }
    }
    const auto prev_self_ts = self_ts_;
    const bool had_self = self_ticks_valid_;
    if (const auto self = linuxos::read_file("/proc/self/stat", 4096)) {
        const auto close = self->rfind(')');
        if (close != std::string::npos) {
            const auto rest = std::string_view(*self).substr(close + 1);
            const auto utime = linuxos::parse_u64_token(rest, 12).value_or(0);
            const auto stime = linuxos::parse_u64_token(rest, 13).value_or(0);
            const auto ticks = utime + stime;
            if (self_ticks_valid_) {
                const auto dt = std::chrono::duration<double>(t0 - self_ts_).count();
                if (dt > 0.0 && ticks >= self_ticks_) {
                    snapshot.stats.self_cpu_percent =
                        100.0 * static_cast<double>(ticks - self_ticks_) / (static_cast<double>(clk_tck_) * dt);
                    snapshot.stats.self_cpu_available = true;
                }
            }
            self_ticks_ = ticks;
            self_ts_ = t0;
            self_ticks_valid_ = true;
        }
    }
    const auto self_dt = had_self ? std::chrono::duration<double>(t0 - prev_self_ts).count() : 0.0;

    if (DIR* dir = ::opendir("/proc/self/task")) {
        std::unordered_map<std::uint32_t, std::uint64_t> next;
        const auto dt = self_dt;
        while (const auto* ent = ::readdir(dir)) {
            if (ent->d_name[0] == '.') {
                continue;
            }
            const auto tid = static_cast<std::uint32_t>(std::strtoul(ent->d_name, nullptr, 10));
            if (tid == 0) {
                continue;
            }
            const auto path = std::string("/proc/self/task/") + ent->d_name + "/stat";
            const auto text = linuxos::read_file(path, 4096);
            if (!text) {
                continue;
            }
            const auto close = text->rfind(')');
            if (close == std::string::npos) {
                continue;
            }
            const auto comm_open = text->find('(');
            std::string name;
            if (comm_open != std::string::npos && close > comm_open + 1) {
                name = text->substr(comm_open + 1, close - comm_open - 1);
            }
            const auto rest = std::string_view(*text).substr(close + 1);
            const auto ticks = linuxos::parse_u64_token(rest, 12).value_or(0) + linuxos::parse_u64_token(rest, 13).value_or(0);
            next[tid] = ticks;
            const auto prev = thread_ticks_.find(tid);
            if (prev != thread_ticks_.end() && dt > 0.0 && ticks >= prev->second) {
                core::ThreadCpu row;
                row.name = name.empty() ? ent->d_name : name;
                row.tid = tid;
                row.percent = 100.0 * static_cast<double>(ticks - prev->second) / (static_cast<double>(clk_tck_) * dt);
                snapshot.stats.threads.push_back(std::move(row));
            }
        }
        ::closedir(dir);
        thread_ticks_ = std::move(next);
    }

    if (const auto status = linuxos::read_file("/proc/self/status", 8192)) {
        const auto pos = status->find("VmRSS:");
        if (pos != std::string::npos) {
            if (const auto kb = linuxos::parse_u64(status->substr(pos + 6))) {
                snapshot.stats.self_rss_bytes = static_cast<double>(*kb) * 1024.0;
                snapshot.stats.self_rss_available = true;
            }
        }
    }
    if (std::ifstream smaps("/proc/self/smaps_rollup"); smaps) {
        std::string line;
        while (std::getline(smaps, line)) {
            if (line.rfind("Pss:", 0) == 0) {
                if (const auto kb = linuxos::parse_u64(line.substr(4))) {
                    snapshot.stats.self_pss_bytes = static_cast<double>(*kb) * 1024.0;
                    snapshot.stats.self_pss_available = true;
                }
                break;
            }
        }
    }
    if (const auto io = linuxos::read_file("/proc/self/io", 1024)) {
        const auto pos = io->find("write_bytes:");
        if (pos != std::string::npos) {
            if (const auto bytes = linuxos::parse_u64(io->substr(pos + 12))) {
                snapshot.stats.self_write_bytes = static_cast<double>(*bytes);
                snapshot.stats.self_write_available = true;
                if (io_write_valid_ && *bytes >= io_write_) {
                    const auto dt = self_dt;
                    if (dt > 0.0) {
                        snapshot.stats.self_write_bytes_per_s =
                            static_cast<double>(*bytes - io_write_) / dt;
                    }
                }
                io_write_ = *bytes;
                io_write_valid_ = true;
            }
        }
    }

    snapshot.stats.total_duration_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return snapshot;
}

} // namespace perflens::collectors
