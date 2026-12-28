#include "Comparison.hpp"

#include "core/temporal/Statistics.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>

namespace perflens::sessions {
namespace {

std::vector<std::string> json_keys_diff(const std::string& a, const std::string& b) {
    std::vector<std::string> diffs;
    const char* watch[] = {"kernel", "governor", "epp", "perflens", "qt", "distribution",
                           "device.gpu", "device.cpu", nullptr};
    for (int i = 0; watch[i]; ++i) {
        const auto ka = a.find(watch[i]);
        const auto kb = b.find(watch[i]);
        if (ka == std::string::npos && kb == std::string::npos) {
            continue;
        }
        if (ka == std::string::npos || kb == std::string::npos) {
            diffs.emplace_back(std::string(watch[i]) + " ausente num dos lados");
            continue;
        }
        const auto slice = [](const std::string& j, std::size_t at) {
            auto end = j.find('"', at + 16);
            return j.substr(at, end == std::string::npos ? 48 : std::min<std::size_t>(64, end - at + 16));
        };
        if (slice(a, ka) != slice(b, kb)) {
            diffs.emplace_back(watch[i]);
        }
    }
    return diffs;
}

void fill_stats(CompareRow& row, const std::vector<double>& va, const std::vector<double>& vb) {
    auto pack = [](const std::vector<double>& v) {
        std::vector<temporal::SamplePoint> p;
        p.reserve(v.size());
        for (std::size_t i = 0; i < v.size(); ++i) {
            p.push_back(temporal::SamplePoint{static_cast<std::int64_t>(i) * 1'000'000'000, v[i]});
        }
        return temporal::compute_stats("m", p);
    };
    const auto sa = pack(va);
    const auto sb = pack(vb);
    row.a_mean = sa.mean;
    row.b_mean = sb.mean;
    row.a_median = sa.median;
    row.b_median = sb.median;
    row.a_p95 = sa.p95;
    row.b_p95 = sb.p95;
    row.p95_valid = sa.p95_valid && sb.p95_valid;
    row.a_p99 = sa.p99;
    row.b_p99 = sb.p99;
    row.p99_valid = sa.p99_valid && sb.p99_valid;
    row.a_min = sa.min;
    row.b_min = sb.min;
    row.a_max = sa.max;
    row.b_max = sb.max;
    row.a_var = sa.variance;
    row.b_var = sb.variance;
    row.abs_mean = row.b_mean - row.a_mean;
    if (std::abs(row.a_mean) > 1e-12) {
        row.rel_mean = row.abs_mean / row.a_mean;
        row.rel_valid = true;
    }
    if (!sa.p99_limitation.empty() || !sb.p99_limitation.empty()) {
        row.note = sa.p99_limitation;
    }
}

} // namespace

CompareResult compare_sessions(const SessionStore& store, const std::string& id_a, const std::string& id_b,
                               AlignMode align, std::int64_t marker_a_ns, std::int64_t marker_b_ns,
                               std::int64_t window_ns) {
    const auto t0 = std::chrono::steady_clock::now();
    CompareResult out;
    const auto a = store.get(id_a);
    const auto b = store.get(id_b);
    if (!a || !b) {
        out.context = "insufficient";
        out.limitations = "Uma das sessões não existe.";
        return out;
    }
    if (a->origin != b->origin) {
        out.context = "insufficient";
        out.limitations = "Comparação directa Live versus Demo não é permitida.";
        return out;
    }
    out.fingerprint_diffs = json_keys_diff(store.fingerprint_json(id_a), store.fingerprint_json(id_b));
    if (out.fingerprint_diffs.empty()) {
        out.context = "compatible";
    } else {
        out.context = "differences";
    }
    if (a->lua_rules_version != b->lua_rules_version) {
        out.fingerprint_diffs.emplace_back("lua_rules");
        out.context = "differences";
    }
    if (a->coverage_ratio < 0.8 || b->coverage_ratio < 0.8) {
        out.context = "insufficient";
        out.limitations += "Cobertura insuficiente para avaliação. ";
    }
    out.limitations +=
        "Compatibilidade de metadados não prova equivalência experimental. "
        "Redução de CPU/GPU não é automaticamente melhoria. "
        "Progresso normalizado é tempo relativo, não progresso do workload. ";

    std::int64_t a0 = 0;
    std::int64_t b0 = 0;
    if (align == AlignMode::Marker) {
        a0 = marker_a_ns;
        b0 = marker_b_ns;
    }
    std::int64_t span = window_ns > 0 ? window_ns : std::min(a->last_sample_ns, b->last_sample_ns);
    if (span <= 0) {
        span = 60'000'000'000ll;
    }

    auto ids = store.metric_ids(id_a);
    const auto ids_b = store.metric_ids(id_b);
    ids.erase(std::remove_if(ids.begin(), ids.end(),
                             [&](const std::string& m) {
                                 return std::find(ids_b.begin(), ids_b.end(), m) == ids_b.end();
                             }),
              ids.end());
    static const char* prefer[] = {"cpu.utilization",
                                   "gpu.utilization",
                                   "memory.used_ratio",
                                   "cpu.temperature.package",
                                   "gpu.temperature",
                                   "cpu.frequency",
                                   "cpu.pressure.some.avg10",
                                   "memory.pressure.some.avg10",
                                   "storage.pressure.some.avg10",
                                   "storage.read_bytes_per_s",
                                   "vram.used_ratio",
                                   nullptr};
    std::vector<std::string> chosen;
    for (int i = 0; prefer[i]; ++i) {
        if (std::find(ids.begin(), ids.end(), prefer[i]) != ids.end()) {
            chosen.emplace_back(prefer[i]);
        }
    }
    for (const auto& m : ids) {
        if (chosen.size() >= 12) {
            break;
        }
        if (std::find(chosen.begin(), chosen.end(), m) == chosen.end()) {
            chosen.push_back(m);
        }
    }
    for (const auto& m : chosen) {
        CompareRow row;
        row.metric_id = m;
        std::int64_t ta0 = a0;
        std::int64_t tb0 = b0;
        std::int64_t ta1 = a0 + span;
        std::int64_t tb1 = b0 + span;
        if (align == AlignMode::Normalized) {
            ta0 = 0;
            tb0 = 0;
            ta1 = a->last_sample_ns;
            tb1 = b->last_sample_ns;
        }
        auto va = store.query_values(id_a, m, ta0, ta1);
        auto vb = store.query_values(id_b, m, tb0, tb1);
        if (va.size() < 8 || vb.size() < 8) {
            row.note = "Observações insuficientes";
            out.rows.push_back(row);
            continue;
        }
        fill_stats(row, va, vb);
        out.rows.push_back(std::move(row));
    }
    out.cost_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return out;
}

} // namespace perflens::sessions
