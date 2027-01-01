#pragma once

#include "MetricStatus.hpp"

#include <chrono>
#include <cmath>
#include <limits>
#include <string>

namespace perflens::core {

enum class ObservationFreshness {
    Fresh,
    Reused,
    Stale
};

[[nodiscard]] constexpr std::string_view to_string(ObservationFreshness freshness) noexcept {
    switch (freshness) {
    case ObservationFreshness::Fresh:
        return "fresh";
    case ObservationFreshness::Reused:
        return "reused";
    case ObservationFreshness::Stale:
        return "stale";
    }
    return "fresh";
}

struct MetricSample {
    std::string id;
    std::string entity;
    double value{std::numeric_limits<double>::quiet_NaN()};
    std::string unit;
    std::chrono::steady_clock::time_point monotonic_ts{};
    std::chrono::system_clock::time_point wall_ts{};
    std::string source;
    MetricStatus status{MetricStatus::Unavailable};
    std::string unavailable_reason;
    ObservationFreshness freshness{ObservationFreshness::Fresh};

    [[nodiscard]] bool has_value() const noexcept {
        return status == MetricStatus::Available && std::isfinite(value);
    }

    [[nodiscard]] bool ingestible() const noexcept {
        return has_value() && freshness == ObservationFreshness::Fresh;
    }
};

} // namespace perflens::core
