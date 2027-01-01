#pragma once

#include "Analytics.hpp"
#include <functional>
#include <map>
#include <tuple>
#include <utility>

namespace perflens::frames {
using ProcessKey = std::pair<std::uint32_t, std::uint64_t>;
using QueueKey = std::tuple<ProcessKey, std::uint64_t, std::uint64_t, std::uint64_t>;
using StreamKey = std::pair<QueueKey, std::uint64_t>;
inline QueueKey queue_key(const Present& p) {
    return {{p.pid, p.process_start}, p.instance, p.device, p.queue};
}

class Registry {
public:
    static constexpr std::size_t max_series = 128, max_intervals = 24'000;
    static constexpr std::uint64_t idle_ns = 1'000'000'000;
    struct Series {
        struct Point {
            std::uint64_t end{}, interval{};
            bool failed{}, invalid_time{}, boundary{};
        };
        struct Window {
            Statistics statistics;
            std::size_t observations{}, failed{}, invalid_times{}, boundaries{};
            double coverage{};
            bool truncated{};
        };
        struct Bucket {
            std::uint64_t min_end{}, min_ns{}, max_end{}, max_ns{}, count{};
        };
        std::deque<Point> recent;
        EventDetector detector;
        Moments session;
        std::uint64_t first{}, last{}, covered{}, count{}, failed{}, invalid_timestamps{}, discontinuities{}, total_intervals{};
        std::uint64_t seq{}, epoch{}, capture_epoch{};
        std::uint64_t removed_through{};
        std::uint64_t inactive_since{};
        bool previous_valid{}, inactive{}, ended{};

        Window window(std::uint64_t width_ns = 0) const {
            Window output;
            std::vector<std::uint64_t> v;
            const auto width = width_ns ? std::min(width_ns, last - first) : last - first;
            const auto from = last - width;
            std::uint64_t retained_ns{};
            for (const auto& p : recent) {
                if (width_ns && (p.end < from || p.end > last)) continue;
                ++output.observations;
                output.failed += p.failed;
                output.invalid_times += p.invalid_time;
                output.boundaries += p.boundary;
                if (p.interval && (!width_ns || p.end - p.interval >= from)) {
                    v.push_back(p.interval);
                    retained_ns += p.interval;
                }
            }
            output.statistics = summarize(std::move(v));
            output.truncated = count > recent.size() && (!width_ns || removed_through >= from);
            output.coverage = width ? std::min(1., double(width_ns ? retained_ns : covered) / width) : 0.;
            return output;
        }
        Statistics stats() const { return window().statistics; }
        std::vector<std::pair<std::uint64_t, std::uint64_t>> peaks(std::size_t n = 10) const {
            std::vector<std::pair<std::uint64_t, std::uint64_t>> top;
            n = std::min(n, recent.size());
            top.reserve(n + 1);
            for (const auto& p : recent) {
                if (!p.interval) continue;
                const auto point = std::pair{p.interval, p.end};
                const auto at = std::lower_bound(top.begin(), top.end(), point, std::greater<>{});
                if (static_cast<std::size_t>(at - top.begin()) >= n) continue;
                top.insert(at, point);
                if (top.size() > n) top.pop_back();
            }
            return top;
        }
        std::vector<Bucket> envelope(std::uint64_t from, std::uint64_t to, unsigned buckets) const {
            if (from >= to || !buckets || buckets > 4096) return {};
            const auto span = to - from;
            const auto width = span / buckets + (span % buckets != 0);
            std::vector<Bucket> result(buckets);
            for (const auto& p : recent) {
                if (!p.interval || p.end < from || p.end >= to) continue;
                auto& b = result[(p.end - from) / width];
                if (!b.count || p.interval < b.min_ns) { b.min_ns = p.interval; b.min_end = p.end; }
                if (!b.count || p.interval > b.max_ns) { b.max_ns = p.interval; b.max_end = p.end; }
                ++b.count;
            }
            return result;
        }
    };
    struct Event {
        StreamKey stream;
        FrameEvent details;
    };
    std::map<StreamKey, Series> series;
    std::deque<Event> events;
    std::uint64_t events_discarded{}, projections_excluded{}, unknown_targets{}, duplicate_targets{};

    explicit Registry(bool collect = true) : collect_(collect) {}

    std::uint64_t observe(const Present& p, std::uint64_t epoch, std::uint64_t capture_epoch, bool missing,
                          bool timing_valid = true, std::uint64_t select_target = 0,
                          std::uint64_t received_ns = 0) {
        const auto key = queue_key(p);
        std::uint64_t selected_interval{};
        for (unsigned i = 0; i < p.target_count; ++i) {
            const auto& target = p.targets[i];
            if (select_target && target.swapchain != select_target) continue;
            if (!target.swapchain) { ++unknown_targets; continue; }
            if (std::any_of(p.targets.begin(), p.targets.begin() + i,
                    [&](const Target& t) { return t.swapchain == target.swapchain; })) {
                ++duplicate_targets;
                continue;
            }
            const StreamKey sk{key, target.swapchain};
            if (!series.contains(sk) && series.size() == max_series) {
                reclaim_idle();
                if (series.size() == max_series) { ++projections_excluded; continue; }
            }
            auto [entry, inserted] = series.try_emplace(sk);
            auto& s = entry->second;
            if (inserted) s.detector = EventDetector(threshold_);
            const bool temporal_gap = s.count && p.enter_ns > s.last && p.enter_ns - s.last > idle_ns;
            if (temporal_gap && !s.inactive) add(sk, {FrameEvent::inactive, s.last + idle_ns, s.last + idle_ns});
            if (s.inactive || temporal_gap) {
                const auto resumed = s.inactive ? std::max({p.enter_ns, s.inactive_since, received_ns}) : p.enter_ns;
                add(sk, {FrameEvent::resumed, resumed, resumed});
            }
            s.inactive = false;
            const bool vk_valid = present_target_valid(p, i);
            const bool valid = vk_valid && timing_valid;
            Series::Point point{p.enter_ns, 0, !vk_valid, !timing_valid, false};
            if (!s.count) {
                s.first = p.enter_ns;
                add(sk, {FrameEvent::stream_start, p.enter_ns, p.enter_ns});
            } else if (!missing && !temporal_gap && s.previous_valid && valid && s.epoch == epoch && s.capture_epoch == capture_epoch
                       && p.enter_ns > s.last && p.enter_ns - s.last <= idle_ns) {
                const auto ns = p.enter_ns - s.last;
                point.interval = ns;
                if (select_target) selected_interval = ns;
                s.covered += ns;
                ++s.total_intervals;
                if (collect_) {
                    s.session.add(ns);
                    if (auto e = s.detector.observe(p.enter_ns, ns)) add(sk, *e);
                }
            } else {
                if (collect_) {
                    if (auto e = s.detector.discontinuity()) add(sk, *e);
                }
                ++s.discontinuities;
                point.boundary = true;
                add(sk, {s.capture_epoch != capture_epoch ? FrameEvent::recording_boundary
                    : missing ? FrameEvent::loss : FrameEvent::gap, p.enter_ns, p.enter_ns});
            }
            s.last = std::max(s.last, p.enter_ns);
            s.seq = p.sequence;
            s.epoch = epoch;
            s.capture_epoch = capture_epoch;
            s.previous_valid = valid;
            if (collect_) {
                if (s.recent.size() == max_intervals) {
                    s.removed_through = std::max(s.removed_through, s.recent.front().end);
                    s.recent.pop_front();
                }
                s.recent.push_back(point);
            }
            ++s.count;
            s.failed += !vk_valid;
            s.invalid_timestamps += !timing_valid;
        }
        return selected_interval;
    }

    void expire(std::uint64_t now) {
        for (auto& [key, s] : series) {
            if (!s.ended && !s.inactive && now > s.last && now - s.last > idle_ns) {
                s.inactive = true;
                s.inactive_since = now;
                add(key, {FrameEvent::inactive, now, now});
            }
        }
    }

    void producer_exited(ProcessKey process, std::uint64_t now) {
        for (auto& [key, s] : series) {
            if (std::get<0>(key.first) != process) continue;
            s.ended = true;
            if (auto e = s.detector.finish()) add(key, *e);
            add(key, {FrameEvent::producer_exit, now, now});
        }
    }

    void reclaim_ended() {
        std::erase_if(series, [](const auto& item) { return item.second.ended; });
        events_discarded += std::erase_if(events, [&](const Event& e) { return !series.contains(e.stream); });
    }

    void reclaim_idle() {
        reclaim_ended();
        if (series.size() < max_series) return;
        auto oldest = series.end();
        for (auto it = series.begin(); it != series.end(); ++it) {
            if (!it->second.inactive) continue;
            if (oldest == series.end() || it->second.last < oldest->second.last) oldest = it;
        }
        if (oldest == series.end()) return;
        series.erase(oldest);
        events_discarded += std::erase_if(events, [&](const Event& e) { return !series.contains(e.stream); });
    }

    void finish() {
        for (auto& [key, s] : series) if (auto e = s.detector.finish()) add(key, *e);
    }

    void set_threshold(double ms) {
        threshold_ = ms;
        for (auto& [key, s] : series) {
            if (auto e = s.detector.finish()) add(key, *e);
            s.detector = EventDetector(ms);
        }
    }

private:
    bool collect_;
    double threshold_{25};
    void add(const StreamKey& key, const FrameEvent& event) {
        if (!collect_) return;
        if (events.size() == 4096) { events.pop_front(); ++events_discarded; }
        events.push_back({key, event});
    }
};
}
