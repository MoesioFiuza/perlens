#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"
#include "platform/linux/Counters.hpp"

#include <string>
#include <unordered_map>

namespace perflens::collectors {

class StorageCollector {
public:
    void collect(core::TelemetrySnapshot& snapshot);
    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

private:
    struct DiskCounters {
        platform::linuxos::CounterSample sectors_read{};
        platform::linuxos::CounterSample sectors_write{};
        platform::linuxos::CounterSample reads{};
        platform::linuxos::CounterSample writes{};
        platform::linuxos::CounterSample read_ticks{};
        platform::linuxos::CounterSample write_ticks{};
        platform::linuxos::CounterSample io_ticks{};
        platform::linuxos::CounterSample weighted{};
    };

    int read_failures_{0};

    void refresh_inventory();
    std::chrono::steady_clock::time_point inventory_ts_{};
    std::vector<core::StorageDeviceView> inventory_;
    std::unordered_map<std::string, std::string> nvme_temperature_paths_;
    std::unordered_map<std::string, DiskCounters> previous_;
};

} // namespace perflens::collectors
