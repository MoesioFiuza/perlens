#pragma once

#include "Observation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace perflens::temporal {

struct SeriesStats {
    std::string metric_id;
    std::size_t n{0};
    bool sufficient{false};
    std::string insufficient_reason;
    double min{0.0};
    double max{0.0};
    double mean{0.0};
    double time_weighted_mean{0.0};
    bool time_weighted{false};
    double median{0.0};
    double variance{0.0};
    double stddev{0.0};
    double p50{0.0};
    double p95{0.0};
    double p99{0.0};
    bool p95_valid{false};
    bool p99_valid{false};
    double ewma{0.0};
    double mad{0.0};
    double slope_per_s{0.0};
    double rate_of_change{0.0};
    std::string percentile_method{"nearest-rank (Hyndman-Fan Type 1)"};
    std::string p99_limitation;
    std::int64_t covered_ns{};
    std::int64_t cadence_ns{};
    bool trend_valid{};
};

// Percentil nearest-rank = Hyndman-Fan Type 1 (inverso da ECDF):
// índice 0-based = ceil(p/100 * n) - 1. Não é Type 3.
// P95 exige n >= 20; P99 exige n >= 40. Abaixo disso o percentil fica inválido.
inline double percentile_nearest_rank(std::span<const double> sorted, double p) {
    if (sorted.empty() || !std::isfinite(p) || p < 0 || p > 100) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double rank = std::ceil((p / 100.0) * static_cast<double>(sorted.size()));
    auto index = static_cast<std::size_t>(std::max(1.0, rank)) - 1;
    if (index >= sorted.size()) {
        index = sorted.size() - 1;
    }
    return sorted[index];
}

inline SeriesStats compute_stats(std::string id, std::span<const SamplePoint> points) {
    SeriesStats out;
    out.metric_id = std::move(id);
    std::vector<SamplePoint> clean;
    if (std::ranges::any_of(points, [](const auto& p) { return !std::isfinite(p.value) || p.monotonic_ns < 0; })
        || std::adjacent_find(points.begin(), points.end(), [](const auto& a, const auto& b) {
            return b.monotonic_ns <= a.monotonic_ns;
        }) != points.end()) {
        bool gap = false;
        for (auto p : points) {
            if (!std::isfinite(p.value) || p.monotonic_ns < 0
                || (!clean.empty() && p.monotonic_ns <= clean.back().monotonic_ns)) {
                gap = true;
                continue;
            }
            p.break_before |= gap;
            gap = false;
            clean.push_back(p);
        }
        points = clean;
    }
    out.n = points.size();
    out.cadence_ns = cadence_ns(points);
    for (std::size_t i = 1; i < points.size(); ++i)
        if (continuous(points[i-1], points[i], out.cadence_ns))
            out.covered_ns += points[i].monotonic_ns - points[i-1].monotonic_ns;
    if (out.n < 3) {
        out.insufficient_reason = "Menos de 3 observações frescas na janela";
        return out;
    }

    std::vector<double> values;
    values.reserve(points.size());
    double minv = points[0].value;
    double maxv = points[0].value;
    double mean = 0.0;
    double m2 = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const double x = points[i].value;
        values.push_back(x);
        minv = std::min(minv, x);
        maxv = std::max(maxv, x);
        const double delta = x - mean;
        mean += delta / static_cast<double>(i + 1);
        m2 += delta * (x - mean);
    }
    out.min = minv;
    out.max = maxv;
    out.mean = mean;
    out.variance = m2 / static_cast<double>(points.size() - 1);
    out.stddev = std::sqrt(std::max(0.0, out.variance));

    double tw_num = 0.0;
    double tw_den = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const double dt = static_cast<double>(points[i].monotonic_ns - points[i - 1].monotonic_ns) / 1e9;
        if (continuous(points[i-1], points[i], out.cadence_ns)) {
            tw_num += points[i - 1].value * dt;
            tw_den += dt;
        }
    }
    if (tw_den > 0.0) {
        out.time_weighted_mean = tw_num / tw_den;
        out.time_weighted = true;
    }

    auto sorted = values;
    std::sort(sorted.begin(), sorted.end());
    out.median = percentile_nearest_rank(sorted, 50.0);
    out.p50 = out.median;
    out.p95_valid = points.size() >= 20;
    out.p99_valid = points.size() >= 40;
    if (out.p95_valid) {
        out.p95 = percentile_nearest_rank(sorted, 95.0);
    }
    if (out.p99_valid) {
        out.p99 = percentile_nearest_rank(sorted, 99.0);
        if (points.size() < 100) {
            out.p99_limitation =
                "P99 nearest-rank com menos de 100 observações é instável na cauda; não tratar como quantil robusto.";
        }
    } else {
        out.p99_limitation = "P99 requer pelo menos 40 observações frescas; não interpretar P50 como cauda.";
    }

    // EWMA com constante de tempo τ = 8 s: α = 1 − exp(−Δt/τ).
    constexpr double kEwmaTauS = 8.0;
    double ewma = values.front();
    for (std::size_t i = 1; i < values.size(); ++i) {
        const double dt = static_cast<double>(points[i].monotonic_ns - points[i - 1].monotonic_ns) / 1e9;
        if (!continuous(points[i-1], points[i], out.cadence_ns)) {
            ewma = values[i];
            continue;
        }
        const double alpha = 1.0 - std::exp(-dt / kEwmaTauS);
        ewma = alpha * values[i] + (1.0 - alpha) * ewma;
    }
    out.ewma = ewma;

    std::vector<double> absdev;
    absdev.reserve(values.size());
    for (double v : values) {
        absdev.push_back(std::abs(v - out.median));
    }
    std::sort(absdev.begin(), absdev.end());
    out.mad = percentile_nearest_rank(absdev, 50.0);

    if (points.size() >= 5) {
        const double t0 = static_cast<double>(points.front().monotonic_ns) / 1e9;
        double sum_t = 0, sum_v = 0, sum_tt = 0, sum_tv = 0;
        const auto n = static_cast<double>(points.size());
        for (const auto& p : points) {
            const double t = static_cast<double>(p.monotonic_ns) / 1e9 - t0;
            sum_t += t;
            sum_v += p.value;
            sum_tt += t * t;
            sum_tv += t * p.value;
        }
        const double den = n * sum_tt - sum_t * sum_t;
        if (std::abs(den) > 1e-12) {
            out.slope_per_s = (n * sum_tv - sum_t * sum_v) / den;
            out.trend_valid = std::isfinite(out.slope_per_s);
        }
        const double dt = static_cast<double>(points.back().monotonic_ns - points.front().monotonic_ns) / 1e9;
        if (dt > 0.0) {
            out.rate_of_change = (points.back().value - points.front().value) / dt;
        }
    }

    out.sufficient = std::isfinite(mean) && std::isfinite(out.variance) && std::isfinite(out.ewma)
        && std::isfinite(out.mad);
    if (!out.sufficient) out.insufficient_reason = "Estatística fora da faixa numérica";
    return out;
}

} // namespace perflens::temporal
