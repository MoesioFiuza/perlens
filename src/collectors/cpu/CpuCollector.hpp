#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"
#include "platform/linux/Counters.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::collectors {

class CpuCollector {
public:
    void collect(core::TelemetrySnapshot& snapshot);
    void collect_policy(core::TelemetrySnapshot& snapshot);
    void collect_energy(core::TelemetrySnapshot& snapshot);
    void emit_cached_policy(core::TelemetrySnapshot& snapshot);
    void emit_inventory(core::TelemetrySnapshot& snapshot) const;

    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

    struct CpuTimes {
        std::uint64_t user{0};
        std::uint64_t nice{0};
        std::uint64_t system{0};
        std::uint64_t idle{0};
        std::uint64_t iowait{0};
        std::uint64_t irq{0};
        std::uint64_t softirq{0};
        std::uint64_t steal{0};

        [[nodiscard]] std::uint64_t total() const {
            return user + nice + system + idle + iowait + irq + softirq + steal;
        }
        [[nodiscard]] std::uint64_t idle_all() const { return idle + iowait; }
    };

private:
    struct LogicalCpu {
        int index{-1};
        int package{0};
        int die{0};
        int core{0};
        CpuTimes times{};
        bool times_valid{false};
    };

    void discover();
    void build_topology();
    void discover_temperatures();
    void discover_energy();
    void parse_stat(std::vector<LogicalCpu>& logical,
                    CpuTimes& aggregate,
                    bool& aggregate_valid,
                    std::uint64_t& ctxt,
                    std::uint64_t& intr);
    void emit_times(core::TelemetrySnapshot& snapshot,
                    const std::string& prefix,
                    const CpuTimes& previous,
                    const CpuTimes& current,
                    bool previous_valid);

    std::chrono::steady_clock::time_point inventory_ts_{};
    core::HardwareTopology hardware_;
    core::HardwareDevice device_;
    std::size_t core_count_{0};
    std::unordered_map<std::string, std::string> temperatures_;
    std::string energy_path_;
    std::string model_;
    CpuTimes previous_total_{};
    bool previous_total_valid_{false};
    std::unordered_map<int, CpuTimes> previous_logical_;
    std::vector<LogicalCpu> topology_;
    platform::linuxos::CounterSample ctxt_{};
    platform::linuxos::CounterSample intr_{};
    double rapl_joules_{0.0};
    std::chrono::steady_clock::time_point rapl_ts_{};
    bool rapl_valid_{false};
    double observed_min_mhz_{-1.0};
    double observed_max_mhz_{-1.0};
    int read_failures_{0};
    std::vector<core::MetricSample> last_policy_;
};

} // namespace perflens::collectors
