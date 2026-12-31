#pragma once

#include "collectors/cpu/CpuCollector.hpp"
#include "collectors/gpu/GpuCollector.hpp"
#include "collectors/memory/MemoryCollector.hpp"
#include "collectors/network/NetworkCollector.hpp"
#include "collectors/processes/ProcessCollector.hpp"
#include "collectors/sensors/SensorCollector.hpp"
#include "collectors/storage/StorageCollector.hpp"
#include "core/telemetry/ITelemetryProvider.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::collectors {

class LinuxTelemetryProvider final : public core::ITelemetryProvider {
public:
    [[nodiscard]] std::string_view id() const noexcept override { return "linux"; }
    [[nodiscard]] core::CollectorCapabilities capabilities() const override;
    [[nodiscard]] core::TelemetrySnapshot collect() override;

    void set_graphic_profile(bool enabled);
    [[nodiscard]] bool graphic_profile() const noexcept { return graphic_; }

private:
    bool due(const std::chrono::steady_clock::time_point& last, std::chrono::milliseconds period,
             std::chrono::steady_clock::time_point now) const;

    CpuCollector cpu_;
    MemoryCollector memory_;
    GpuCollector gpu_;
    StorageCollector storage_;
    NetworkCollector network_;
    ProcessCollector processes_;
    SensorCollector sensors_;
    std::uint64_t tick_{0};
    bool graphic_{false};
    std::vector<core::ProcessRecord> last_processes_;
    std::vector<core::SensorView> last_sensors_;
    std::vector<core::MetricSample> last_cpu_;
    std::vector<core::MetricSample> last_storage_;
    std::vector<core::MetricSample> last_network_;
    std::chrono::steady_clock::time_point last_cpu_ts_{};
    std::chrono::steady_clock::time_point last_gpu_ts_{};
    std::chrono::steady_clock::time_point last_vram_ts_{};
    std::chrono::steady_clock::time_point last_thermal_ts_{};
    std::chrono::steady_clock::time_point last_memory_ts_{};
    std::chrono::steady_clock::time_point last_storage_ts_{};
    std::chrono::steady_clock::time_point last_network_ts_{};
    std::chrono::steady_clock::time_point last_sensors_ts_{};
    std::chrono::steady_clock::time_point last_processes_ts_{};
    std::chrono::steady_clock::time_point last_policy_ts_{};
    std::chrono::steady_clock::time_point last_link_ts_{};
    std::uint64_t self_ticks_{0};
    std::chrono::steady_clock::time_point self_ts_{};
    bool self_ticks_valid_{false};
    long clk_tck_{0};
    std::unordered_map<std::uint32_t, std::uint64_t> thread_ticks_;
    std::uint64_t io_write_{0};
    bool io_write_valid_{false};
};

} // namespace perflens::collectors
