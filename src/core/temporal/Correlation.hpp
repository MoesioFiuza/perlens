#pragma once

#include "Observation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace perflens::temporal {

struct CorrelationResult {
    std::string metric_a;
    std::string metric_b;
    double pearson{0.0};
    double spearman{0.0};
    int lag_steps{0};
    double lag_seconds{0.0};
    std::size_t pairs{0};
    double coverage{0.0};
    bool valid{false};
    std::string reason;
    std::string limitation{"Correlação não implica causalidade."};
    double frequency_hz{};
    double aligned_fraction{};
    std::int64_t tolerance_ns{};
    bool regular{};
};

inline double pearson(const std::vector<double>& x, const std::vector<double>& y) {
    const auto n = static_cast<double>(x.size());
    if (n < 2 || x.size() != y.size()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double mx = 0, my = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        mx += x[i];
        my += y[i];
    }
    mx /= n;
    my /= n;
    double num = 0, dx = 0, dy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double a = x[i] - mx;
        const double b = y[i] - my;
        num += a * b;
        dx += a * a;
        dy += b * b;
    }
    if (dx <= 0 || dy <= 0 || !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(num)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return std::clamp(num / std::sqrt(dx) / std::sqrt(dy), -1., 1.);
}

inline std::vector<double> ranks(const std::vector<double>& values) {
    std::vector<std::size_t> idx(values.size());
    for (std::size_t i = 0; i < idx.size(); ++i) {
        idx[i] = i;
    }
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return values[a] < values[b]; });
    std::vector<double> rank(values.size());
    for (std::size_t i = 0; i < idx.size();) {
        std::size_t j = i;
        while (j + 1 < idx.size() && values[idx[j + 1]] == values[idx[i]]) {
            ++j;
        }
        const double r = 0.5 * static_cast<double>(i + j) + 1.0;
        for (std::size_t k = i; k <= j; ++k) {
            rank[idx[k]] = r;
        }
        i = j + 1;
    }
    return rank;
}

inline double lag1_acf(const std::vector<double>& v) {
    if (v.size() < 12) {
        return 0.0;
    }
    std::vector<double> a(v.begin(), v.end() - 1);
    std::vector<double> b(v.begin() + 1, v.end());
    return pearson(a, b);
}

// Pearson/Spearman permanecem em defasagem 0. Uma defasagem só é anotada se for
// única, material, com pares suficientes, e a série não for quase constante em acf.
inline void apply_limited_lag(CorrelationResult& out, const std::vector<double>& xs, const std::vector<double>& ys,
                              double step_seconds) {
    out.lag_steps = 0;
    out.lag_seconds = 0.0;
    if (!out.valid || xs.size() < 12 || ys.size() != xs.size()) {
        return;
    }
    if (std::abs(lag1_acf(xs)) > 0.85) {
        out.limitation =
            "Correlação não implica causalidade. Autocorrelação elevada: defasagem não varrida.";
        return;
    }
    const int max_lag = std::min(3, static_cast<int>(xs.size() / 4));
    if (max_lag < 1) {
        out.limitation = "Correlação não implica causalidade. Associação a defasagem 0.";
        return;
    }
    const double r0 = std::abs(out.pearson);
    int hits = 0;
    int hit_lag = 0;
    for (int lag = -max_lag; lag <= max_lag; ++lag) {
        if (lag == 0) {
            continue;
        }
        std::vector<double> x2;
        std::vector<double> y2;
        if (lag > 0) {
            if (xs.size() <= static_cast<std::size_t>(lag)) {
                continue;
            }
            x2.assign(xs.begin(), xs.end() - static_cast<std::size_t>(lag));
            y2.assign(ys.begin() + lag, ys.end());
        } else {
            const int k = -lag;
            if (ys.size() <= static_cast<std::size_t>(k)) {
                continue;
            }
            x2.assign(xs.begin() + k, xs.end());
            y2.assign(ys.begin(), ys.end() - static_cast<std::size_t>(k));
        }
        if (x2.size() < 12) {
            continue;
        }
        const double r = pearson(x2, y2);
        if (std::abs(r) >= 0.55 && std::abs(r) >= r0 + 0.20) {
            ++hits;
            hit_lag = lag;
        }
    }
    if (hits == 1) {
        out.lag_steps = hit_lag;
        out.lag_seconds = static_cast<double>(hit_lag) * step_seconds;
        out.limitation =
            "Correlação não implica causalidade. Defasagem exploratória única; r e ρ são de lag 0. "
            "Sinal positivo: a segunda série atrasa-se relativamente à primeira.";
    } else if (hits > 1) {
        out.limitation =
            "Correlação não implica causalidade. Várias defasagens passam o limiar; nenhuma é selecionada.";
    } else {
        out.limitation = "Correlação não implica causalidade. Associação a defasagem 0.";
    }
}

inline CorrelationResult correlate_aligned(const std::string& a,
                                           const std::string& b,
                                           const std::vector<SamplePoint>& xa,
                                           const std::vector<SamplePoint>& xb,
                                           std::int64_t tolerance_ns,
                                           std::int64_t window_ns = 0) {
    CorrelationResult out;
    out.metric_a = a;
    out.metric_b = b;
    auto clean = [](const auto& input) {
        std::vector<SamplePoint> points;
        points.reserve(input.size());
        bool gap = false;
        for (auto p : input) {
            if (!std::isfinite(p.value) || p.monotonic_ns < 0
                || (!points.empty() && p.monotonic_ns <= points.back().monotonic_ns)) {
                gap = true;
                continue;
            }
            p.break_before |= gap;
            gap = false;
            points.push_back(p);
        }
        return points;
    };
    auto slow = clean(xa), fast = clean(xb);
    if (slow.empty() || fast.empty()) { out.reason = "Amostras insuficientes"; return out; }
    auto step = cadence_ns(slow), fine = cadence_ns(fast);
    const bool reverse = step < fine;
    if (reverse) { slow.swap(fast); std::swap(step, fine); }
    out.tolerance_ns = std::clamp<std::int64_t>(tolerance_ns, 0, fine / 2);
    std::vector<double> xs;
    std::vector<double> ys;
    std::int64_t covered = 0;
    std::size_t previous_i{}, previous_j{};
    out.regular = step > 0;
    std::size_t j = 0;
    for (std::size_t i = 0; i < slow.size() && j < fast.size(); ++i) {
        const auto t = slow[i].monotonic_ns;
        auto distance = [&](std::size_t k) { return std::abs(fast[k].monotonic_ns - t); };
        while (j + 1 < fast.size() && distance(j + 1) < distance(j)) ++j;
        if (distance(j) > out.tolerance_ns) continue;
        if (!xs.empty()) {
            const auto dt = t - slow[previous_i].monotonic_ns;
            const auto df = fast[j].monotonic_ns - fast[previous_j].monotonic_ns;
            bool complete = i == previous_i + 1 && continuous(slow[previous_i], slow[i], step);
            for (auto k = previous_j + 1; complete && k <= j; ++k)
                complete = continuous(fast[k-1], fast[k], fine);
            if (complete) covered += std::min(dt, df);
            if (!complete || std::abs(dt - step) > step / 10 || std::abs(df - step) > step / 10)
                out.regular = false;
        }
        xs.push_back(slow[i].value);
        ys.push_back(fast[j].value);
        previous_i = i;
        previous_j = j++;
    }
    if (reverse) xs.swap(ys);
    out.pairs = xs.size();
    const auto span = window_ns > 0 ? window_ns
        : std::max(slow.back().monotonic_ns, fast.back().monotonic_ns)
            - std::min(slow.front().monotonic_ns, fast.front().monotonic_ns);
    out.coverage = span > 0 ? std::min(1., double(covered) / span) : 0.;
    out.frequency_hz = span > 0 ? out.pairs * 1e9 / span : 0.;
    out.aligned_fraction = double(out.pairs) / slow.size();
    if (out.pairs < 12) {
        out.reason = "Amostras insuficientes";
        return out;
    }

    auto var_zero = [](const std::vector<double>& v) {
        double minv = v.front(), maxv = v.front();
        for (double x : v) {
            minv = std::min(minv, x);
            maxv = std::max(maxv, x);
        }
        return maxv - minv < 1e-12;
    };
    if (var_zero(xs) || var_zero(ys)) {
        out.reason = "Variância nula numa das séries";
        return out;
    }

    out.pearson = pearson(xs, ys);
    out.spearman = pearson(ranks(xs), ranks(ys));
    out.valid = std::isfinite(out.pearson) && std::isfinite(out.spearman);
    if (!out.valid) {
        out.reason = "Correlação indefinida";
    } else if (out.regular) {
        apply_limited_lag(out, xs, ys, step / 1e9);
    } else {
        out.limitation = "Série irregular: defasagem não estimada. Correlação não implica causalidade.";
    }
    return out;
}

} // namespace perflens::temporal
