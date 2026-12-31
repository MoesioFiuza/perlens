#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"
#include "platform/linux/Counters.hpp"

#include <vector>

namespace perflens::collectors {

class MemoryCollector {
public:
    void collect(core::TelemetrySnapshot& snapshot);
    void emit_cached(core::TelemetrySnapshot& snapshot);
    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

private:
    std::vector<core::MetricSample> last_samples_;
    std::chrono::steady_clock::time_point inventory_ts_{};
    std::vector<std::string> zram_devices_;

    platform::linuxos::CounterSample swap_in_{};
    platform::linuxos::CounterSample swap_out_{};
    platform::linuxos::CounterSample pgfault_{};
    platform::linuxos::CounterSample pgmajfault_{};
    int read_failures_{0};
};

} // namespace perflens::collectors
