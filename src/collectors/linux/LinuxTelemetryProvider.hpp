#pragma once

#include "collectors/cpu/CpuCollector.hpp"
#include "collectors/gpu/GpuCollector.hpp"
#include "collectors/memory/MemoryCollector.hpp"
#include "collectors/network/NetworkCollector.hpp"
#include "collectors/processes/ProcessCollector.hpp"
#include "collectors/sensors/SensorCollector.hpp"
#include "collectors/storage/StorageCollector.hpp"
#include "core/telemetry/ITelemetryProvider.hpp"
#include "platform/linux/Counters.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace perflens::collectors {

class LinuxTelemetryProvider final : public core::ITelemetryProvider {
public:
    [[nodiscard]] std::string_view id() const noexcept override { return "linux"; }
    [[nodiscard]] core::CollectorCapabilities capabilities() const override;
    [[nodiscard]] core::TelemetrySnapshot collect() override;

    void set_graphic_profile(bool enabled);
    [[nodiscard]] bool graphic_profile() const noexcept { return requested_graphic_.load(std::memory_order_relaxed); }
    // Collector thread only, before collect(). Replaces the complete set.
    void set_monitored_processes(std::vector<std::pair<std::uint32_t, std::uint64_t>> monitored);

private:
    struct GroupClock {
        std::chrono::steady_clock::time_point cycle{};
        std::chrono::steady_clock::time_point mono{};
        std::chrono::system_clock::time_point wall{};
    };
    struct TaskSample {
        std::uint64_t starttime{};
        platform::linuxos::CounterSample cpu;
    };
    int collect_self(core::TelemetrySnapshot& snapshot);
    int collect_threads(std::chrono::steady_clock::time_point now);

    CpuCollector cpu_;
    MemoryCollector memory_;
    GpuCollector gpu_;
    StorageCollector storage_;
    NetworkCollector network_;
    ProcessCollector processes_;
    SensorCollector sensors_;
    std::atomic<bool> requested_graphic_{false};
    bool graphic_{false};
    std::unordered_map<std::string_view, GroupClock> clocks_;
    std::string hostname_;
    std::vector<core::ProcessRecord> last_processes_;
    std::vector<core::SensorView> last_sensors_;
    std::vector<core::StorageDeviceView> last_disks_;
    std::vector<core::NetworkInterfaceView> last_interfaces_;
    std::vector<core::MetricSample> last_cpu_;
    std::vector<core::MetricSample> last_storage_;
    std::vector<core::MetricSample> last_network_;
    platform::linuxos::CounterSample self_ticks_{};
    platform::linuxos::CounterSample io_write_{};
    std::optional<std::uint64_t> pss_kb_;
    std::unordered_map<std::uint32_t, TaskSample> thread_ticks_;
    std::vector<core::ThreadCpu> last_threads_;
};

} // namespace perflens::collectors
