#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace perflens::core {

struct CollectorTiming {
    std::string id;
    double duration_ms{0.0};
    bool ran{false};
    int read_failures{0};
    // Time of the observation, retained when ran == false.
    std::chrono::steady_clock::time_point monotonic_ts{};
    std::chrono::system_clock::time_point wall_ts{};
};

struct ThreadCpu {
    std::string name;
    std::uint32_t tid{0};
    double percent{0.0};
};

struct CollectionStats {
    double total_duration_ms{0.0};
    double lag_ms{0.0};
    std::uint64_t dropped_snapshots{0};
    std::size_t stored_samples{0};
    double self_cpu_percent{-1.0};
    bool self_cpu_available{false};
    double self_rss_bytes{0.0};
    bool self_rss_available{false};
    double self_pss_bytes{0.0};
    bool self_pss_available{false};
    double self_write_bytes{0.0};
    double self_write_bytes_per_s{-1.0};
    bool self_write_available{false};
    std::vector<ThreadCpu> threads;
    double engine_duration_ms{0.0};
    double qml_apply_ms{0.0};
    bool engine_deferred{false};
    double lua_duration_ms{0.0};
    bool lua_deferred{false};
    int lua_produced{0};
    int lua_failed{0};
    std::vector<CollectorTiming> collectors;
};

} // namespace perflens::core
