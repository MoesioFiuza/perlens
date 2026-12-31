#pragma once

#include "Protocol.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <numeric>
#include <optional>
#include <vector>

namespace perflens::frames {
struct Statistics {
    std::size_t n{};
    double mean{}, fps{}, min{}, max{}, median{}, p50{}, variance{}, deviation{}, mad{};
    std::optional<double> p95, p99, p999, low1, low01;
    std::array<std::size_t, 9> histogram{};
};
inline constexpr std::array<unsigned, 8> histogram_ms{4, 7, 9, 17, 26, 34, 50, 100};
struct Moments {
    std::uint64_t n{};
    double mean{}, m2{}, min{}, max{};
    std::array<std::size_t, 9> histogram{};
    void add(std::uint64_t ns) {
        const auto ms = ns / 1e6;
        if (!n) min = max = ms;
        min = std::min(min, ms);
        max = std::max(max, ms);
        const auto delta = ms - mean;
        mean += delta / ++n;
        m2 += delta * (ms - mean);
        ++histogram[std::upper_bound(histogram_ms.begin(), histogram_ms.end(), ms) - histogram_ms.begin()];
    }
};
inline double median_sorted(const auto& v) {
    const auto i = v.size() / 2;
    return (double(v[i]) + double(v[(v.size() - 1) / 2])) / 2;
}
template<class T>
inline bool sort_observations(std::vector<T>& values, const std::atomic<bool>* cancel) {
    if (!cancel) { std::ranges::sort(values); return true; }
    constexpr std::size_t chunk = 16'384;
    for (std::size_t i = 0; i < values.size(); i += chunk) {
        if (cancel->load(std::memory_order_relaxed)) return false;
        std::sort(values.begin() + i, values.begin() + std::min(values.size(), i + chunk));
    }
    for (std::size_t width = chunk; width < values.size(); width *= 2) {
        for (std::size_t i = 0; i + width < values.size(); i += 2 * width) {
            if (cancel->load(std::memory_order_relaxed)) return false;
            std::inplace_merge(values.begin() + i, values.begin() + i + width,
                               values.begin() + std::min(values.size(), i + 2 * width));
        }
    }
    return !cancel->load(std::memory_order_relaxed);
}
inline Statistics summarize(std::vector<std::uint64_t> v, const std::atomic<bool>* cancel = nullptr,
                            std::vector<std::uint64_t>* ordered = nullptr) {
    Statistics a;
    a.n = v.size();
    if (v.empty()) return a;
    Moments moments;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (cancel && i % 4096 == 0 && cancel->load(std::memory_order_relaxed)) return {};
        moments.add(v[i]);
    }
    const auto n = v.size();
    a.mean = moments.mean;
    a.histogram = moments.histogram;
    if (a.mean > 0) a.fps = 1000 / a.mean;
    a.variance = moments.m2 / n;
    a.deviation = std::sqrt(std::max(0., a.variance));
    if (!sort_observations(v, cancel)) return {};
    auto rank = [&](unsigned p) { return v[(n * p + 999) / 1000 - 1] / 1e6; };
    auto slow = [&](unsigned fraction) {
        const auto count = (n + fraction - 1) / fraction;
        return 1e9 * count / std::accumulate(v.end() - count, v.end(), 0.0);
    };
    a.min = v.front() / 1e6;
    a.max = v.back() / 1e6;
    a.median = median_sorted(v) / 1e6;
    a.p50 = rank(500);
    if (n >= 20) a.p95 = rank(950);
    if (n >= 100) { a.p99 = rank(990); a.low1 = slow(100); }
    if (n >= 1000) { a.p999 = rank(999); a.low01 = slow(1000); }
    std::vector<double> deviations;
    deviations.reserve(n);
    for (auto x : v) deviations.push_back(std::abs(x / 1e6 - a.median));
    if (!sort_observations(deviations, cancel)) return {};
    a.mad = median_sorted(deviations);
    if (ordered) *ordered = std::move(v);
    return a;
}

struct FrameEvent {
    enum Kind { spike, slow_sequence, sustained, gap, loss, stream_start,
        inactive, resumed, producer_exit, recording_boundary } kind;
    std::uint64_t start{}, end{};
    double peak_ms{}, threshold_ms{}, reference_ms{}, mad_ms{};
    unsigned intervals{};
};

class EventDetector {
public:
    explicit EventDetector(double absolute_ms = 25) : absolute_ms_(absolute_ms) {}
    std::optional<FrameEvent> observe(std::uint64_t end, std::uint64_t ns) {
        const auto ms = ns / 1e6;
        // Refresh bounded robust reference once every eight normal samples.
        if (reference_.size() >= 16 && dirty_ >= 8) {
            std::vector<double> sorted(reference_.begin(), reference_.end());
            std::ranges::sort(sorted);
            median_ = median_sorted(sorted);
            for (auto& x : sorted) x = std::abs(x - median_);
            std::ranges::sort(sorted);
            mad_ = median_sorted(sorted);
            dirty_ = 0;
        }
        const double threshold = std::max({absolute_ms_, median_ * 1.5, median_ + std::max(2., 6 * mad_)});
        if (median_ > 0 && ms > threshold) {
            if (!pending_) pending_ = FrameEvent{FrameEvent::spike, end - ns, end, ms, threshold, median_, mad_, 0};
            auto& e = *pending_;
            e.end = end;
            e.peak_ms = std::max(e.peak_ms, ms);
            ++e.intervals;
            if (e.end - e.start >= 500'000'000) e.kind = FrameEvent::sustained;
            else if (e.intervals > 1) e.kind = FrameEvent::slow_sequence;
            return {};
        }
        if (reference_.size() == 64) reference_.pop_front();
        reference_.push_back(ms);
        ++dirty_;
        return finish();
    }
    std::optional<FrameEvent> finish() { auto out = pending_; pending_.reset(); return out; }
    std::optional<FrameEvent> discontinuity() {
        reference_.clear();
        median_ = mad_ = 0;
        dirty_ = 0;
        return finish();
    }
private:
    double absolute_ms_, median_{}, mad_{};
    unsigned dirty_{};
    std::deque<double> reference_;
    std::optional<FrameEvent> pending_;
};
}
