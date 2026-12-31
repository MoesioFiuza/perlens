#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"
#include "platform/linux/Counters.hpp"

#include <string>
#include <unordered_map>

namespace perflens::collectors {

class NetworkCollector {
public:
    void collect(core::TelemetrySnapshot& snapshot);
    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

private:
    struct IfaceCounters {
        platform::linuxos::CounterSample rx_bytes{};
        platform::linuxos::CounterSample tx_bytes{};
        platform::linuxos::CounterSample rx_packets{};
        platform::linuxos::CounterSample tx_packets{};
        platform::linuxos::CounterSample rx_errors{};
        platform::linuxos::CounterSample tx_errors{};
        platform::linuxos::CounterSample rx_dropped{};
        platform::linuxos::CounterSample tx_dropped{};
    };

    std::unordered_map<std::string, IfaceCounters> previous_;
    std::chrono::steady_clock::time_point inventory_ts_{};
    std::unordered_map<std::string, std::string> kinds_;
    platform::linuxos::CounterSample tcp_retrans_{};
    int read_failures_{0};
};

} // namespace perflens::collectors
