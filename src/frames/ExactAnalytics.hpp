#pragma once

#include "Analytics.hpp"
#include <tuple>

namespace perflens::frames {
// Fixed-memory, exact order statistics for a replayable scan of integer nanoseconds.
// No temporary tables/files, no long-lived SQLite reader and no work in Live ingestion.
template<class Scan>
std::optional<Statistics> exact_statistics(const Scan& scan) {
    Moments m;
    bool invalid{};
    if (!scan([&](std::uint64_t ns) {
        if (ns && ns <= 1'000'000'000) m.add(ns);
        else invalid = true;
    }) || invalid) return {};
    Statistics out;
    out.n = m.n;
    if (!m.n) return out;
    out.mean = m.mean;
    out.fps = 1000 / m.mean;
    out.variance = m.m2 / m.n;
    out.deviation = std::sqrt(std::max(0., out.variance));
    out.min = m.min;
    out.max = m.max;
    out.histogram = m.histogram;
    struct Selection {
        std::uint64_t rank{}, prefix{}, above_count{}, above_sum{};
        bool used{};
    };
    struct Bin { std::uint64_t n{}, sum{}; };
    const auto select = [&](auto& choices, auto transform) {
        using Choices = std::remove_reference_t<decltype(choices)>;
        constexpr auto size = std::tuple_size_v<Choices>;
        for (int shift = 24; shift >= 0; shift -= 8) {
            std::array<std::array<Bin, 256>, size> bins{};
            if (!scan([&](std::uint64_t ns) {
                const auto x = transform(ns);
                for (std::size_t i = 0; i < size; ++i) {
                    if (!choices[i].used || (x >> (shift + 8)) != choices[i].prefix) continue;
                    auto& b = bins[i][(x >> shift) & 255u];
                    ++b.n;
                    b.sum += x;
                }
            })) return false;
            for (std::size_t i = 0; i < size; ++i) {
                auto& s = choices[i];
                if (!s.used) continue;
                unsigned j = 0;
                for (; j < 256 && s.rank >= bins[i][j].n; ++j) s.rank -= bins[i][j].n;
                if (j == 256) return false; // source changed since the preceding pass
                s.prefix = 256 * s.prefix + j;
                for (++j; j < 256; ++j) {
                    s.above_count += bins[i][j].n;
                    s.above_sum += bins[i][j].sum;
                }
            }
        }
        return true;
    };
    const auto rank = [&](unsigned p) { return (m.n * p + 999) / 1000 - 1; };
    const auto slow1 = (m.n + 99) / 100, slow01 = (m.n + 999) / 1000;
    std::array<Selection, 8> values{{
        {(m.n - 1) / 2, 0, 0, 0, true}, {m.n / 2, 0, 0, 0, true}, {rank(500), 0, 0, 0, true},
        {rank(950), 0, 0, 0, m.n >= 20}, {rank(990), 0, 0, 0, m.n >= 100},
        {rank(999), 0, 0, 0, m.n >= 1000}, {m.n - slow1, 0, 0, 0, m.n >= 100},
        {m.n - slow01, 0, 0, 0, m.n >= 1000}
    }};
    if (!select(values, [](auto ns) { return ns; })) return {};
    const auto median2 = values[0].prefix + values[1].prefix;
    out.median = median2 / 2e6;
    out.p50 = values[2].prefix / 1e6;
    if (values[3].used) out.p95 = values[3].prefix / 1e6;
    if (values[4].used) out.p99 = values[4].prefix / 1e6;
    if (values[5].used) out.p999 = values[5].prefix / 1e6;
    const auto low = [](const Selection& v, std::uint64_t n) {
        return 1e9 * n / (v.above_sum + (n - v.above_count) * v.prefix);
    };
    if (values[6].used) out.low1 = low(values[6], slow1);
    if (values[7].used) out.low01 = low(values[7], slow01);
    std::array<Selection, 2> dev{{{(m.n - 1) / 2, 0, 0, 0, true}, {m.n / 2, 0, 0, 0, true}}};
    if (!select(dev, [&](auto ns) { return 2 * ns > median2 ? 2 * ns - median2 : median2 - 2 * ns; })) return {};
    out.mad = (dev[0].prefix + dev[1].prefix) / 4e6;
    return out;
}
}
