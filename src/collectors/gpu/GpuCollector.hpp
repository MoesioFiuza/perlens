#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"

#include <string>
#include <vector>

namespace perflens::collectors {

class GpuCollector {
public:
    void collect(core::TelemetrySnapshot& snapshot);
    void collect_memory(core::TelemetrySnapshot& snapshot);
    void collect_thermal(core::TelemetrySnapshot& snapshot);
    void replay_util(core::TelemetrySnapshot& snapshot);
    void replay_memory(core::TelemetrySnapshot& snapshot);
    void replay_thermal(core::TelemetrySnapshot& snapshot);
    void collect_link(core::TelemetrySnapshot& snapshot);
    void replay_link(core::TelemetrySnapshot& snapshot);
    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

private:
    struct Device {
        std::string card;
        std::string pci;
        std::string vendor;
        std::string device_id;
        std::string driver;
        std::string hwmon;
    };

    void discover();
    void emit_link(core::TelemetrySnapshot& snapshot, const Device& gpu);

    bool discovered_{false};
    std::vector<Device> devices_;
    int read_failures_{0};
    std::vector<core::MetricSample> last_link_;
    std::vector<core::MetricSample> last_util_;
    std::vector<core::MetricSample> last_memory_;
    std::vector<core::MetricSample> last_thermal_;
};

} // namespace perflens::collectors
