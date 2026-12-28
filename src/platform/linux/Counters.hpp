#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace perflens::platform::linuxos {

struct CounterSample {
    std::uint64_t value{0};
    std::chrono::steady_clock::time_point ts{};
    bool valid{false};
};

[[nodiscard]] inline std::optional<double> rate_per_second(const CounterSample& previous,
                                                           const CounterSample& current) {
    if (!previous.valid || !current.valid) {
        return std::nullopt;
    }
    if (current.ts <= previous.ts) {
        return std::nullopt;
    }
    if (current.value < previous.value) {
        return std::nullopt; // reinício de contador
    }
    const auto dt = std::chrono::duration<double>(current.ts - previous.ts).count();
    if (dt <= 0.0) {
        return std::nullopt;
    }
    return static_cast<double>(current.value - previous.value) / dt;
}

[[nodiscard]] inline std::optional<double> delta(const std::uint64_t previous, const std::uint64_t current) {
    if (current < previous) {
        return std::nullopt;
    }
    return static_cast<double>(current - previous);
}

} // namespace perflens::platform::linuxos
