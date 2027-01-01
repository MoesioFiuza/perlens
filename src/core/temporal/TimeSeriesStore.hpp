#pragma once

#include "Observation.hpp"
#include "core/history/SeriesHistory.hpp"
#include "core/telemetry/MetricSample.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::temporal {

inline constexpr auto kSeriesCapacity = core::SeriesHistory::max_points;
inline constexpr auto kRetentionNs = core::SeriesHistory::retention_ns;

class TimeSeriesStore {
public:
    void ingest(const core::MetricSample& sample, std::int64_t period = 0) {
        if (sample.freshness == core::ObservationFreshness::Reused) return;
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            sample.monotonic_ts.time_since_epoch())
                            .count();
        if (ns < 0) return;
        series_.append(sample.id, sample.ingestible() ? sample.value : std::numeric_limits<double>::quiet_NaN(), ns, period);
        if (sample.ingestible() && contains(sample.id) && last_ns(sample.id) == ns && sample.unit.size() <= 64)
            units_[sample.id] = sample.unit;
        newest_ns_ = std::max(newest_ns_, ns);
    }
    void advance(std::int64_t now) { series_.advance(now); }
    [[nodiscard]] bool unavailable(const std::string& id, std::int64_t cursor) const {
        return series_.unavailable(id, cursor);
    }

    [[nodiscard]] std::vector<SamplePoint> window(const std::string& id,
                                                  std::int64_t start_ns,
                                                  std::int64_t end_ns) const {
        std::vector<SamplePoint> out;
        const auto& row = series_.points(id);
        const auto begin = std::ranges::lower_bound(row, start_ns, {}, &core::TimedValue::monotonic_ns);
        const auto end = std::ranges::upper_bound(begin, row.end(), end_ns, {}, &core::TimedValue::monotonic_ns);
        out.reserve(end - begin);
        for (auto i = begin; i != end; ++i) out.push_back({i->monotonic_ns, i->value, i->break_before, i->period_ns});
        return out;
    }

    [[nodiscard]] std::int64_t newest_ns() const noexcept { return newest_ns_; }

    [[nodiscard]] std::int64_t oldest_tracked_ns() const {
        std::int64_t oldest = newest_ns_;
        bool any = false;
        for (const auto& [id, _] : units_) {
            const auto& row = series_.points(id);
            if (!row.empty()) {
                oldest = std::min(oldest, row.front().monotonic_ns);
                any = true;
            }
        }
        return any ? oldest : 0;
    }

    [[nodiscard]] std::size_t stored_samples() const {
        return series_.stored_samples();
    }

    [[nodiscard]] std::string unit(const std::string& id) const {
        const auto it = units_.find(id);
        return it == units_.end() ? std::string() : it->second;
    }

    [[nodiscard]] bool contains(const std::string& id) const { return !series_.points(id).empty(); }

    [[nodiscard]] std::int64_t last_ns(const std::string& id) const {
        const auto& row = series_.points(id);
        return row.empty() ? 0 : row.back().monotonic_ns;
    }

private:
    core::SeriesHistory series_{kSeriesCapacity};
    std::unordered_map<std::string, std::string> units_;
    std::int64_t newest_ns_{0};
};

} // namespace perflens::temporal
