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

    std::unordered_map<std::string, DiskCounters> previous_;
    std::unordered_map<std::string, std::string> models_;
};

} // namespace perflens::collectors
