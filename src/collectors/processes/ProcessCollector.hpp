#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"
#include "platform/linux/Counters.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace perflens::collectors {

class ProcessCollector {
public:
    using Identity = std::pair<std::uint32_t, std::uint64_t>;
    [[nodiscard]] bool set_monitored_processes(std::vector<Identity> monitored);
    void collect(core::TelemetrySnapshot& snapshot);
    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

private:
    struct Metadata {
        std::chrono::steady_clock::time_point ts{};
        std::int32_t uid{-1};
        std::string user;
        std::string cgroup;
        double read_bytes{-1};
        double write_bytes{-1};
        std::int64_t voluntary_switches{-1};
        std::int64_t involuntary_switches{-1};
    };
    struct Prev {
        std::uint64_t starttime{};
        platform::linuxos::CounterSample cpu;
        Metadata metadata;
    };

    std::vector<std::uint32_t> select_pids();
    Metadata read_metadata(const std::string& base, std::chrono::steady_clock::time_point now);

    std::vector<Identity> monitored_;
    std::size_t cursor_{0};
    std::unordered_map<std::uint32_t, Prev> previous_;
    std::unordered_map<std::int32_t, std::string> uid_names_;
    int read_failures_{0};
};

} // namespace perflens::collectors
