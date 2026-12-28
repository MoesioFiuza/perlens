#include "LinuxTelemetryProvider.hpp"

#include <chrono>
#include <unistd.h>

#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"
#include "platform/linux/SystemIdentity.hpp"

#include "collectors/SampleFactory.hpp"

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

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
    ++tick_;
    const auto t0 = std::chrono::steady_clock::now();
    core::TelemetrySnapshot snapshot;
    snapshot.monotonic_ts = t0;
    snapshot.wall_ts = std::chrono::system_clock::now();
    snapshot.capabilities = capabilities();
    snapshot.collection_state = "live";
    snapshot.collection_detail = "Somente leitura";
    snapshot.interval = std::chrono::milliseconds{1000};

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

    timed("cpu", true, [&] {
        cpu_.collect(snapshot);
        cpu_.collect_energy(snapshot);
        if (tick_ == 1 || tick_ % 5 == 0) {
            cpu_.collect_policy(snapshot);
        } else {
            cpu_.emit_cached_policy(snapshot);
        }
    }, cpu_.last_read_failures());

    timed("gpu", true, [&] {
        gpu_.collect(snapshot);
        if (tick_ == 1 || tick_ % 10 == 0) {
            gpu_.collect_link(snapshot);
        } else {
            gpu_.replay_link(snapshot);
        }
    }, gpu_.last_read_failures());

    timed("memory", true, [&] { memory_.collect(snapshot); }, memory_.last_read_failures());
    timed("storage", true, [&] { storage_.collect(snapshot); }, storage_.last_read_failures());
    timed("network", true, [&] { network_.collect(snapshot); }, network_.last_read_failures());

    if (tick_ == 1 || tick_ % 2 == 0) {
        timed("sensors", true, [&] {
            sensors_.collect(snapshot);
            last_sensors_ = snapshot.sensors;
        });
        timed("processes", true, [&] {
            processes_.collect(snapshot);
            last_processes_ = snapshot.processes;
        }, processes_.last_read_failures());
    } else {
        timed("sensors", false, [&] {});
        timed("processes", false, [&] {});
        snapshot.sensors = last_sensors_;
        snapshot.processes = last_processes_;
    }

    const auto identity = platform::linuxos::read_system_identity();
    snapshot.topology.root.label = identity.hostname.empty() ? "Máquina" : identity.hostname;

    if (const auto uptime = platform::linuxos::read_file("/proc/uptime", 64)) {
        if (const auto seconds = platform::linuxos::parse_f64(*uptime)) {
            snapshot.samples.insert_or_assign(
                "system.uptime_seconds",
                make_sample("system.uptime_seconds", *seconds, "s", "collector.system",
                            snapshot.monotonic_ts, snapshot.wall_ts));
        }
    }

    if (clk_tck_ <= 0) {
        clk_tck_ = ::sysconf(_SC_CLK_TCK);
        if (clk_tck_ <= 0) {
            clk_tck_ = 100;
        }
    }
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
    if (const auto status = linuxos::read_file("/proc/self/status", 8192)) {
        const auto pos = status->find("VmRSS:");
        if (pos != std::string::npos) {
            if (const auto kb = linuxos::parse_u64(status->substr(pos + 6))) {
                snapshot.stats.self_rss_bytes = static_cast<double>(*kb) * 1024.0;
                snapshot.stats.self_rss_available = true;
            }
        }
    }

    snapshot.stats.total_duration_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return snapshot;
}

} // namespace perflens::collectors
