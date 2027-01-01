#pragma once

#include "core/telemetry/MetricSample.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace perflens::temporal {

struct SamplePoint {
    std::int64_t monotonic_ns{0};
    double value{0.0};
    bool break_before{};
    std::int64_t period_ns{};
};

inline std::int64_t cadence_ns(std::span<const SamplePoint> points) {
    std::vector<std::int64_t> steps;
    steps.reserve(points.size());
    for (std::size_t i = 1; i < points.size(); ++i) {
        const auto a = points[i-1].monotonic_ns, b = points[i].monotonic_ns;
        if (!points[i].break_before && a >= 0 && b > a) steps.push_back(b - a);
    }
    if (steps.empty()) return 0;
    const auto mid = steps.begin() + (steps.size() - 1) / 2;
    std::nth_element(steps.begin(), mid, steps.end());
    return *mid;
}

inline bool continuous(const SamplePoint& a, const SamplePoint& b, std::int64_t cadence) {
    if (b.period_ns > 0) cadence = b.period_ns;
    return !b.break_before && a.monotonic_ns >= 0 && b.monotonic_ns > a.monotonic_ns
        && cadence > 0 && b.monotonic_ns - a.monotonic_ns <= 1.5 * cadence;
}

struct WindowSpec {
    int seconds{60};
    std::int64_t start_ns{0};
    std::int64_t end_ns{0};
};

} // namespace perflens::temporal
