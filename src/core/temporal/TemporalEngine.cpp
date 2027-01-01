#include "TemporalEngine.hpp"

#include "Statistics.hpp"

#include <chrono>
#include <cmath>

namespace perflens::temporal {
namespace {

constexpr const char* kTracked[] = {
    "cpu.utilization",
    "gpu.utilization",
    "memory.used_ratio",
    "vram.used_ratio",
    "cpu.frequency",
    "cpu.temperature.package",
    "storage.pressure.some.avg10",
    "network.rx_bytes_per_s",
    "network.tcp.retrans_per_s",
    "storage.read_bytes_per_s",
    "storage.write_bytes_per_s",
    "cpu.pressure.some.avg10",
    "memory.pressure.some.avg10",
    "gpu.power",
    "demo.correlated",
    "demo.uncorrelated",
};

std::int64_t to_ns(std::chrono::steady_clock::time_point tp) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(tp.time_since_epoch()).count();
}

} // namespace

void TemporalEngine::set_window_seconds(int seconds) {
    if (seconds == 10 || seconds == 30 || seconds == 60 || seconds == 300 || seconds == 900) {
        window_seconds_ = seconds;
    }
}

void TemporalEngine::set_follow_live(bool follow) {
    follow_live_ = follow;
    cursor_expired_ = false;
}

void TemporalEngine::set_cursor_ns(std::int64_t ns) {
    if (ns < 0) return;
    follow_live_ = false;
    cursor_ns_ = ns;
}

void TemporalEngine::set_selected_metrics(std::vector<std::string> ids) {
    if (!ids.empty() && ids.size() <= 6) {
        selected_ = std::move(ids);
    }
}

std::vector<SamplePoint> TemporalEngine::series(const std::string& id) const {
    return store_.window(id, window_start_ns_, window_end_ns_);
}

TemporalEvent* TemporalEngine::active(EventType type, const std::string& metric) {
    for (auto& event : events_) {
        if (event.active && event.type == type && event.metric == metric) {
            return &event;
        }
    }
    return nullptr;
}

void TemporalEngine::close_event(TemporalEvent& event, std::int64_t now_ns) {
    event.active = false;
    event.end_ns = now_ns;
    cooldown_until_[std::string(to_string(event.type)) + ":" + event.metric] =
        now_ns + 5'000'000'000LL;
}

void TemporalEngine::ingest(const core::TelemetrySnapshot& snapshot) {
    ingest_live(snapshot);
    refresh_view();
}

void TemporalEngine::ingest_live(const core::TelemetrySnapshot& snapshot) {
    const auto t0 = std::chrono::steady_clock::now();
    const auto end = to_ns(snapshot.monotonic_ts);
    if (end <= live_.window_end_ns) return;
    store_.advance(end);
    const auto tick = std::clamp<std::int64_t>(snapshot.interval.count(), 100, 5000) * 1'000'000;
    for (const char* id : kTracked) {
        const auto* sample = core::find_sample(snapshot, id);
        if (!sample || to_ns(sample->monotonic_ts) > end) continue;
        auto& skipped = reused_ns_[id];
        if (sample->freshness == core::ObservationFreshness::Reused) {
            skipped = std::min<std::int64_t>(skipped + tick, 10'000'000'000LL);
        } else {
            store_.ingest(*sample, tick + skipped);
            skipped = 0;
        }
    }

    detect(snapshot);
    while (events_.size() > 128) {
        const auto oldest = std::ranges::find_if(events_, [](const auto& e) { return !e.active; });
        if (oldest == events_.end()) break;
        events_.erase(oldest);
    }
    static const std::vector<std::string> metrics(std::begin(kTracked), std::end(kTracked));
    live_ = analyze(metrics, 60, to_ns(snapshot.monotonic_ts), t0, true);
    last_engine_ms_ = live_.engine_ms;
    deferred_ = live_.deferred;
}

void TemporalEngine::refresh_view() {
    const auto now_ns = live_.window_end_ns;
    if (follow_live_ || cursor_ns_ == 0) {
        cursor_ns_ = now_ns;
        cursor_expired_ = false;
    } else {
        const auto oldest = store_.oldest_tracked_ns();
        cursor_expired_ = oldest == 0 || cursor_ns_ < oldest || cursor_ns_ > now_ns;
    }

    window_end_ns_ = follow_live_ ? now_ns : cursor_ns_;
    window_start_ns_ = window_end_ns_ - static_cast<std::int64_t>(window_seconds_) * 1'000'000'000LL;
    if (window_start_ns_ < 0) {
        window_start_ns_ = 0;
    }

    evidence_ = analyze(selected_, window_seconds_, window_end_ns_, std::chrono::steady_clock::now(), false);
}

EvidencePack TemporalEngine::analyze(const std::vector<std::string>& metrics, int seconds, std::int64_t end,
                                     std::chrono::steady_clock::time_point start, bool live) const {
    EvidencePack pack;
    pack.window_start_ns = std::max<std::int64_t>(0, end - seconds * 1'000'000'000LL);
    pack.window_end_ns = end;
    pack.window_seconds = seconds;
    pack.metrics = metrics;
    pack.stored_samples = store_.stored_samples();
    pack.limitations.push_back("Sem interpolação de lacunas.");
    pack.limitations.push_back("Leituras reutilizadas não entram nas estatísticas.");
    pack.limitations.push_back("Correlação não implica causalidade.");

    auto elapsed = [&] { return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count(); };
    const bool reuse = !live && end == live_.window_end_ns && seconds == live_.window_seconds;
    for (const auto& id : metrics) {
        if (elapsed() >= kBudgetMs) { pack.deferred = true; break; }
        if (reuse) {
            auto it = std::ranges::find(live_.stats, id, &SeriesStats::metric_id);
            if (it != live_.stats.end()) pack.stats.push_back(*it);
            else pack.deferred = true;
        } else {
            pack.stats.push_back(compute_stats(id, store_.window(id, pack.window_start_ns, end)));
        }
    }

    if (reuse) {
        pack.deferred |= live_.deferred;
        for (const auto& c : live_.correlations)
            if (std::ranges::find(metrics, c.metric_a) != metrics.end()
                && std::ranges::find(metrics, c.metric_b) != metrics.end()) pack.correlations.push_back(c);
    } else {
        static const std::pair<const char*, const char*> kPairs[] = {
            {"cpu.utilization", "gpu.utilization"},
            {"cpu.utilization", "memory.used_ratio"},
            {"gpu.utilization", "vram.used_ratio"},
            {"cpu.utilization", "storage.read_bytes_per_s"},
            {"cpu.utilization", "demo.correlated"},
            {"cpu.utilization", "demo.uncorrelated"},
        };
        for (const auto& [a, b] : kPairs) {
            if (std::ranges::find(metrics, a) == metrics.end() || std::ranges::find(metrics, b) == metrics.end()
                || (std::string_view(b).starts_with("demo.") && !store_.contains(b))) continue;
            if (elapsed() >= kBudgetMs) { pack.deferred = true; break; }
            pack.correlations.push_back(correlate_aligned(
                a, b, store_.window(a, pack.window_start_ns, end),
                store_.window(b, pack.window_start_ns, end), 1'500'000'000LL, seconds * 1'000'000'000LL));
        }
    }

    for (const auto& event : events_) {
        if (event.start_ns > end || event.end_ns < pack.window_start_ns) continue;
        if (live && event.insufficient) continue;
        auto& copy = pack.events.emplace_back(event);
        if (copy.end_ns > end) {
            // The last observed value may be in the future relative to the cursor.
            copy.end_ns = end;
            copy.active = false;
            copy.insufficient = true;
        }
    }
    pack.engine_ms = elapsed();
    pack.deferred |= pack.engine_ms > kBudgetMs;
    if (pack.deferred) pack.limitations.push_back("Análise parcial");
    return pack;
}

void TemporalEngine::detect(const core::TelemetrySnapshot& snapshot) {
    const auto end = to_ns(snapshot.monotonic_ts);
    auto now_ns = end;
    auto open = [&](EventType type, const std::string& metric, double observed, double baseline,
                    double threshold, const std::string& evidence) {
        const auto key = std::string(to_string(type)) + ":" + metric;
        if (const auto cool = cooldown_until_.find(key); cool != cooldown_until_.end() && now_ns < cool->second) {
            return;
        }
        if (active(type, metric) != nullptr) {
            auto* ev = active(type, metric);
            ev->observed = observed;
            ev->end_ns = now_ns;
            return;
        }
        TemporalEvent event;
        event.id = "ev-" + std::to_string(++event_seq_);
        event.type = type;
        event.metric = metric;
        event.entity = metric;
        event.start_ns = now_ns;
        event.end_ns = now_ns;
        event.active = true;
        event.observed = observed;
        event.baseline = baseline;
        event.threshold = threshold;
        event.evidence = evidence;
        events_.push_back(std::move(event));
    };

    auto maybe_close = [&](EventType type, const std::string& metric, bool still) {
        if (auto* ev = active(type, metric)) {
            if (!still) close_event(*ev, now_ns);
            else {
                ev->end_ns = now_ns;
                if (type != EventType::Instability)
                    ev->observed = core::find_sample(snapshot, metric)->value;
            }
        }
    };

    auto win = [&](const char* id, std::size_t minimum = 5) {
        std::vector<SamplePoint> points;
        const auto* s = core::find_sample(snapshot, id);
        auto& last = last_evaluated_[id];
        if (s && s->freshness == core::ObservationFreshness::Reused) return points;
        now_ns = s ? to_ns(s->monotonic_ts) : end;
        if (now_ns <= last || now_ns > end) return points;
        last = now_ns;
        if (s && s->ingestible() && store_.last_ns(id) == now_ns) {
            points = store_.window(id, now_ns - 30'000'000'000LL, now_ns);
            std::size_t begin = points.size();
            if (begin) --begin;
            while (begin && continuous(points[begin-1], points[begin], points[begin].period_ns)) --begin;
            points.erase(points.begin(), points.begin() + begin);
        }
        if (points.size() < minimum) {
            for (auto& event : events_) {
                if (event.active && event.metric == id && event.type != EventType::CollectionGap) {
                    event.active = false;
                    event.insufficient = true;
                    // Keep the timestamp of the last supporting observation.
                }
            }
            points.clear();
        }
        return points;
    };

    const auto cpu = win("cpu.utilization");
    if (cpu.size() >= 5) {
        const auto stats = compute_stats("cpu.utilization", cpu);
        const double scale = stats.mad > 1e-6 ? stats.mad : (stats.stddev > 1e-6 ? stats.stddev : 0.0);
        const double last = cpu.back().value;
        const bool spike = scale > 0.0 ? last > stats.median + 4.0 * scale && last >= 80.0
                                       : last >= 90.0;
        const bool drop = scale > 0.0 ? last < stats.median - 4.0 * scale && last <= 12.0
                                      : last <= 5.0;
        if (spike) {
            open(EventType::Spike, "cpu.utilization", last, stats.median, stats.median + 4.0 * scale,
                 "Valor acima da mediana + 4·MAD, com histerese a 75 %.");
        }
        maybe_close(EventType::Spike, "cpu.utilization", last >= 75.0);
        if (drop) {
            open(EventType::Drop, "cpu.utilization", last, stats.median, stats.median - 4.0 * scale,
                 "Queda abrupta relativamente à mediana.");
        }
        maybe_close(EventType::Drop, "cpu.utilization", last <= 18.0);
        if (last >= 90.0) {
            open(EventType::ThresholdCross, "cpu.utilization", last, 90.0, 90.0,
                 "Cruzamento de limiar 90 % (histerese 80 %).");
        }
        maybe_close(EventType::ThresholdCross, "cpu.utilization", last >= 80.0);
        if (stats.sufficient && std::abs(stats.slope_per_s) > 0.8 && cpu.size() >= 8) {
            open(EventType::SustainedShift, "cpu.utilization", last, stats.mean, stats.slope_per_s,
                 "Tendência sustentada na janela de 30 s.");
        }
        maybe_close(EventType::SustainedShift, "cpu.utilization", std::abs(stats.slope_per_s) > 0.4);
        if (stats.mean > 1.0 && stats.stddev / stats.mean > 0.45) {
            open(EventType::Instability, "cpu.utilization", stats.stddev, stats.mean, 0.45,
                 "Desvio padrão elevado relativamente à média.");
        }
        maybe_close(EventType::Instability, "cpu.utilization",
                    stats.mean > 1.0 && stats.stddev / stats.mean > 0.35);
        if (scale > 0.0 && std::abs(last - stats.median) > 5.0 * scale) {
            open(EventType::BaselineDeviation, "cpu.utilization", last, stats.median, 5.0 * scale,
                 "Desvio de baseline (5·MAD).");
        }
        maybe_close(EventType::BaselineDeviation, "cpu.utilization",
                    scale > 0.0 && std::abs(last - stats.median) > 3.0 * scale);
    }

    const auto gpu = win("gpu.utilization");
    if (gpu.size() >= 5) {
        const auto stats = compute_stats("gpu.utilization", gpu);
        const double last = gpu.back().value;
        if (last + 25.0 < stats.median) {
            open(EventType::Drop, "gpu.utilization", last, stats.median, stats.median - 25.0,
                 "Queda de utilização gráfica.");
        }
        maybe_close(EventType::Drop, "gpu.utilization", last + 15.0 < stats.median);
    }

    auto pressure = [&](const char* id, double enter, double leave) {
        const auto pts = win(id, 3);
        if (pts.size() < 3) {
            return;
        }
        const double last = pts.back().value;
        if (last >= enter) {
            open(EventType::PressurePeriod, id, last, enter, enter, "PSI some acima do limiar.");
        }
        maybe_close(EventType::PressurePeriod, id, last >= leave);
    };
    pressure("cpu.pressure.some.avg10", 10.0, 6.0);
    pressure("memory.pressure.some.avg10", 10.0, 6.0);
    pressure("storage.pressure.some.avg10", 10.0, 6.0);

    const auto mem = win("memory.used_ratio");
    if (mem.size() >= 5 && mem.back().value >= 85.0) {
        open(EventType::PressurePeriod, "memory.used_ratio", mem.back().value, 85.0, 85.0,
             "Utilização de memória elevada.");
    }
    if (!mem.empty()) {
        maybe_close(EventType::PressurePeriod, "memory.used_ratio", mem.back().value >= 80.0);
    }

    const auto* cpu_sample = core::find_sample(snapshot, "cpu.utilization");
    now_ns = cpu_sample ? to_ns(cpu_sample->monotonic_ts) : end;
    if (now_ns <= last_fresh_ns_ || now_ns > end
        || (cpu_sample && cpu_sample->freshness == core::ObservationFreshness::Reused)) return;
    const bool cpu_fresh = cpu_sample && cpu_sample->ingestible();
    const auto nominal = std::clamp<std::int64_t>(snapshot.interval.count(), 100, 5000);
    const auto limit = nominal * 2'500'000;
    if (last_fresh_ns_ > 0 && (!cpu_fresh || now_ns - last_fresh_ns_ > limit)) {
        open(EventType::CollectionGap, "cpu.utilization",
             static_cast<double>(now_ns - last_fresh_ns_) / 1e6, nominal, limit / 1e6,
             "Lacuna de coleta ou amostra de CPU não fresca.");
    }
    if (cpu_fresh) {
        maybe_close(EventType::CollectionGap, "cpu.utilization", false);
        last_fresh_ns_ = now_ns;
    }
}

} // namespace perflens::temporal
