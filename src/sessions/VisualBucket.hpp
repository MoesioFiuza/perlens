#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace perflens::sessions {

// Keep the first/last sample and both extrema in observation order. Each point
// carries the most recent break so reducing a series again cannot bridge a gap.
template<class Time>
class VisualBucket {
    struct Break {
        std::size_t index{};
        Time time{};
    };
    struct Point {
        std::size_t index{};
        Time time{};
        double value{};
        Break before;
    };
    std::size_t index_{};
    Break gap_;
    Point first_, min_, max_, last_;

public:
    static constexpr std::size_t max_output = 9; // four points, up to five breaks

    void add(Time t, std::optional<double> value) {
        ++index_;
        if (!value || !std::isfinite(*value)) {
            gap_ = {index_, t};
            return;
        }
        last_ = {index_, t, *value, gap_};
        if (!first_.index) first_ = min_ = max_ = last_;
        if (*value < min_.value) min_ = last_;
        if (*value >= max_.value) max_ = last_;
    }

    [[nodiscard]] bool has_gap() const { return gap_.index != 0; }

    template<class Append>
    void visit(Append append) const {
        std::array points{first_, min_, max_, last_};
        if (min_.index > max_.index) std::swap(points[1], points[2]);
        std::size_t previous{};
        for (const auto& point : points) {
            if (point.index <= previous) continue;
            if (point.before.index > previous) append(point.before.time, std::optional<double>{});
            append(point.time, std::optional<double>{point.value});
            previous = point.index;
        }
        if (gap_.index > previous) append(gap_.time, std::optional<double>{});
    }
};

} // namespace perflens::sessions
