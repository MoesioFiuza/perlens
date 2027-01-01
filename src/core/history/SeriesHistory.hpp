#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::core {

struct TimedValue {
    double value{0.0};
    std::int64_t monotonic_ns{-1};
    bool break_before{};
    std::int64_t gap_start{-1};
    std::int64_t period_ns{};
};

class SeriesHistory {
public:
    static constexpr std::int64_t retention_ns = 900'000'000'000LL;
    // 100 ms is the scheduler floor. Slots are allocated only as observations arrive.
    static constexpr std::size_t max_points = 9'001;
    static constexpr std::size_t max_series = 32;
    explicit SeriesHistory(std::size_t capacity_per_series)
        : capacity_(std::clamp<std::size_t>(capacity_per_series, 1, max_points)) {}

    void advance(std::int64_t now) {
        if (now <= newest_) return;
        newest_ = now;
        for (auto& [_, row] : series_) {
            while (!row.points.empty() && row.points.front().monotonic_ns >= 0
                   && row.points.front().monotonic_ns < now - retention_ns)
                row.points.pop_front();
        }
    }

    void append(const std::string& id, double value, std::int64_t monotonic_ns = -1, std::int64_t period = 0) {
        if (id.empty() || id.size() > 128 || (!series_.contains(id) && series_.size() >= max_series)) return;
        if (monotonic_ns >= 0) {
            if (monotonic_ns < newest_ - retention_ns) return;
            advance(monotonic_ns);
        }
        auto& row = series_[id];
        if (monotonic_ns >= 0 && monotonic_ns <= row.last_seen) return;
        row.last_seen = monotonic_ns;
        if (!std::isfinite(value)) {
            if (row.gap_start < 0) row.gap_start = monotonic_ns;
            return;
        }
        if (row.points.size() == capacity_) row.points.pop_front();
        row.points.push_back({value, monotonic_ns, row.gap_start >= 0, row.gap_start, period});
        row.gap_start = -1;
    }

    [[nodiscard]] const std::deque<TimedValue>& points(const std::string& id) const {
        static const std::deque<TimedValue> empty;
        const auto it = series_.find(id);
        return it == series_.end() ? empty : it->second.points;
    }

    [[nodiscard]] bool unavailable(const std::string& id, std::int64_t cursor) const {
        const auto it = series_.find(id);
        if (it == series_.end()) return true;
        const auto& row = it->second;
        const auto next = std::ranges::upper_bound(row.points, cursor, {}, &TimedValue::monotonic_ns);
        const auto gap = next == row.points.end() ? row.gap_start : next->gap_start;
        return next == row.points.begin() || (gap >= 0 && gap <= cursor);
    }

    [[nodiscard]] std::vector<double> values(const std::string& id) const {
        std::vector<double> out;
        for (const auto& p : points(id)) out.push_back(p.value);
        return out;
    }

    [[nodiscard]] std::vector<std::int64_t> times(const std::string& id) const {
        std::vector<std::int64_t> out;
        for (const auto& p : points(id)) out.push_back(p.monotonic_ns);
        return out;
    }

    void clear() { series_.clear(); newest_ = 0; }

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

    [[nodiscard]] std::size_t stored_samples() const {
        std::size_t n = 0;
        for (const auto& [_, buffer] : series_) {
            n += buffer.points.size();
        }
        return n;
    }

private:
    struct Row {
        std::deque<TimedValue> points;
        std::int64_t last_seen{-1};
        std::int64_t gap_start{-1};
    };
    std::size_t capacity_;
    std::int64_t newest_{};
    std::unordered_map<std::string, Row> series_;
};

} // namespace perflens::core
