#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace perflens::collectors {

class ProcessCollector {
public:
    void collect(core::TelemetrySnapshot& snapshot);
    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

private:
    struct Key {
        std::int32_t pid{0};
        std::uint64_t starttime{0};
        bool operator==(const Key& other) const = default;
    };
    struct KeyHash {
        std::size_t operator()(const Key& key) const noexcept {
            return (static_cast<std::size_t>(key.pid) << 1) ^ static_cast<std::size_t>(key.starttime);
        }
    };
    struct Prev {
        std::uint64_t cpu_time{0};
        std::uint64_t read_bytes{0};
        std::uint64_t write_bytes{0};
        std::chrono::steady_clock::time_point ts{};
    };
    struct Identity {
        std::int32_t uid{0};
        std::string user;
        std::string cgroup;
        bool io_available{false};
        double read_bytes{0};
        double write_bytes{0};
        std::int64_t voluntary_switches{0};
        std::int64_t involuntary_switches{0};
    };

    std::unordered_map<Key, Prev, KeyHash> previous_;
    std::unordered_map<Key, Identity, KeyHash> identity_;
    std::unordered_map<std::int32_t, std::string> uid_names_;
    long clk_tck_{0};
    long page_size_{0};
    int read_failures_{0};
    int tick_{0};
};

} // namespace perflens::collectors
