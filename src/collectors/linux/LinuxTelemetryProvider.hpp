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
#include <vector>

namespace perflens::collectors {

class LinuxTelemetryProvider final : public core::ITelemetryProvider {
public:
    [[nodiscard]] std::string_view id() const noexcept override { return "linux"; }
    [[nodiscard]] core::CollectorCapabilities capabilities() const override;
    [[nodiscard]] core::TelemetrySnapshot collect() override;

private:
    CpuCollector cpu_;
    MemoryCollector memory_;
    GpuCollector gpu_;
    StorageCollector storage_;
    NetworkCollector network_;
    ProcessCollector processes_;
    SensorCollector sensors_;
    std::uint64_t tick_{0};
    std::vector<core::ProcessRecord> last_processes_;
    std::vector<core::SensorView> last_sensors_;
    std::uint64_t self_ticks_{0};
    std::chrono::steady_clock::time_point self_ts_{};
    bool self_ticks_valid_{false};
    long clk_tck_{0};
};

} // namespace perflens::collectors
