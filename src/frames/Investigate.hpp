#pragma once

#include "Analytics.hpp"
#include "core/temporal/Correlation.hpp"
#include "core/temporal/Statistics.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace perflens::frames {

inline constexpr std::int64_t kNs = 1'000'000'000;
inline constexpr int kMaxWindowSeconds = 30;
inline constexpr int kMinPairs = 12;

enum class Support { consistent, partial, insufficient, contradictory };

inline const char* to_string(Support s) {
    switch (s) {
    case Support::consistent:
        return "consistent";
    case Support::partial:
        return "partial";
    case Support::insufficient:
        return "insufficient";
    case Support::contradictory:
        return "contradictory";
    }
    return "insufficient";
}

struct RegionStats {
    std::size_t n{0};
    double mean{0};
    double median{0};
    double min{0};
    double max{0};
    double p95{0};
    bool p95_valid{false};
    bool complete{false};
    std::int64_t start_ns{0};
    std::int64_t end_ns{0};
    std::int64_t coverage_ns{0};
};

struct EvidenceItem {
    std::string id;
    std::string metric;
    std::string entity;
    std::string source;
    std::string fact;
    std::string interpretation;
    double reference{0};
    double observed{0};
    double delta{0};
    double relative{0};
    std::int64_t timestamp_ns{0};
    int lag_steps{0};
    std::int64_t resolution_ns{0};
    double coverage{0};
    std::size_t observations{0};
    bool available{false};
    bool favorable{false};
    std::string limitation;
};

struct Hypothesis {
    std::string id;
    std::string title;
    Support support{Support::insufficient};
    std::string observation;
    std::string interpretation;
    std::vector<std::string> met;
    std::vector<std::string> missing;
    std::vector<std::string> contrary;
};

struct MetricBand {
    std::string id;
    std::string unit;
    std::string entity{"system"};
    std::string source{"telemetry"};
    bool rate{false};
    std::int64_t resolution_ns{kNs};
    std::vector<temporal::SamplePoint> points;
};

struct FrameInterval {
    std::uint64_t end_ns{};
    std::uint64_t interval_ns{};
    bool failed{};
    bool boundary{};
};

struct ProcessMatch {
    std::uint32_t pid{};
    std::uint64_t starttime{};
    std::string name;
    bool confirmed{false};
    std::string limitation;
};

struct InvestigationQuery {
    std::string session_id;
    std::string stream_id;
    std::string event_id;
    FrameEvent event;
    std::int64_t origin_ns{0};
    int window_seconds{5};
    std::vector<FrameInterval> frames;
    std::vector<MetricBand> metrics;
    bool future_complete{true};
    bool capture_loss{false};
    bool clocks_aligned{true};
    std::optional<ProcessMatch> process;
    std::string clock_note{"CLOCK_MONOTONIC e steady_clock no mesmo domínio quando o autoteste coincide."};
};

struct ChartSeries {
    std::string id;
    std::string unit;
    bool rate{false};
    std::int64_t resolution_ns{kNs};
    std::vector<temporal::SamplePoint> points;
    std::string limitation;
};

struct InvestigationResult {
    std::string session_id;
    std::string stream_id;
    std::string event_id;
    int window_seconds{0};
    std::int64_t origin_ns{0};
    std::int64_t before_start{0};
    std::int64_t after_end{0};
    RegionStats frames_before;
    RegionStats frames_event;
    RegionStats frames_after;
    bool posterior_complete{false};
    bool preliminary{false};
    std::vector<EvidenceItem> evidence;
    std::vector<Hypothesis> hypotheses;
    std::vector<ChartSeries> charts;
    std::vector<temporal::CorrelationResult> associations;
    std::optional<ProcessMatch> process;
    std::vector<std::string> limitations;
    double cost_ms{0};
};

inline int clamp_window(int seconds) {
    if (seconds < 1) {
        return 1;
    }
    return seconds > kMaxWindowSeconds ? kMaxWindowSeconds : seconds;
}

inline RegionStats region_of(std::span<const temporal::SamplePoint> pts, std::int64_t a, std::int64_t b,
                             bool complete) {
    std::vector<temporal::SamplePoint> cut;
    for (const auto& p : pts) {
        if (p.monotonic_ns >= a && p.monotonic_ns < b) {
            cut.push_back(p);
        }
    }
    RegionStats out;
    out.start_ns = a;
    out.end_ns = b;
    out.complete = complete;
    out.n = cut.size();
    if (cut.size() >= 2) {
        out.coverage_ns = cut.back().monotonic_ns - cut.front().monotonic_ns;
    }
    if (cut.empty()) {
        return out;
    }
    std::vector<double> values;
    values.reserve(cut.size());
    double sum = 0;
    out.min = out.max = cut.front().value;
    for (const auto& p : cut) {
        values.push_back(p.value);
        sum += p.value;
        out.min = std::min(out.min, p.value);
        out.max = std::max(out.max, p.value);
    }
    out.mean = sum / static_cast<double>(cut.size());
    std::ranges::sort(values);
    out.median = values[values.size() / 2];
    if (cut.size() >= 3) {
        const auto st = temporal::compute_stats({}, cut);
        out.p95 = st.p95;
        out.p95_valid = st.p95_valid;
    }
    return out;
}

inline std::vector<temporal::SamplePoint> frame_points(std::span<const FrameInterval> frames, std::int64_t a,
                                                       std::int64_t b) {
    std::vector<temporal::SamplePoint> out;
    for (const auto& f : frames) {
        if (f.failed || f.boundary || !f.interval_ns || f.interval_ns > kNs) {
            continue;
        }
        const auto t = static_cast<std::int64_t>(f.end_ns);
        if (t >= a && t < b) {
            out.push_back({t, static_cast<double>(f.interval_ns) / 1e6});
        }
    }
    return out;
}

inline std::int64_t median_step(std::span<const temporal::SamplePoint> pts) {
    if (pts.size() < 2) {
        return kNs;
    }
    std::vector<std::int64_t> dt;
    dt.reserve(pts.size());
    for (std::size_t i = 1; i < pts.size(); ++i) {
        const auto d = pts[i].monotonic_ns - pts[i - 1].monotonic_ns;
        if (d > 0) {
            dt.push_back(d);
        }
    }
    if (dt.empty()) {
        return kNs;
    }
    std::ranges::sort(dt);
    return dt[dt.size() / 2];
}

// One hardware sample → at most one frametime aggregate. Frames stay available unbinned for inspection.
inline std::vector<temporal::SamplePoint> bin_frames(std::span<const temporal::SamplePoint> frames,
                                                     std::span<const temporal::SamplePoint> metric,
                                                     std::int64_t half) {
    std::vector<temporal::SamplePoint> out;
    if (metric.empty() || frames.empty() || half <= 0) {
        return out;
    }
    std::size_t i = 0;
    for (const auto& m : metric) {
        std::vector<double> acc;
        while (i < frames.size() && frames[i].monotonic_ns < m.monotonic_ns - half) {
            ++i;
        }
        auto j = i;
        while (j < frames.size() && frames[j].monotonic_ns <= m.monotonic_ns + half) {
            acc.push_back(frames[j].value);
            ++j;
        }
        if (acc.empty()) {
            continue;
        }
        std::ranges::sort(acc);
        out.push_back({m.monotonic_ns, acc[acc.size() / 2]});
    }
    return out;
}

inline temporal::CorrelationResult associate(const std::string& metric, std::span<const temporal::SamplePoint> frames,
                                             std::span<const temporal::SamplePoint> hw, std::int64_t tolerance) {
    temporal::CorrelationResult r;
    r.metric_a = "frametime.ms";
    r.metric_b = metric;
    r.limitation = "Correlação não implica causalidade. Associação a defasagem 0.";
    const auto binned = bin_frames(frames, hw, std::max<std::int64_t>(tolerance / 2, 1));
    if (binned.size() < kMinPairs || hw.size() < kMinPairs) {
        r.reason = "Observações insuficientes para correlação (mínimo 12 pares)";
        return r;
    }
    std::vector<double> xs, ys;
    std::vector<char> used(hw.size(), 0);
    std::size_t j = 0;
    for (const auto& pa : binned) {
        while (j + 1 < hw.size() && hw[j + 1].monotonic_ns <= pa.monotonic_ns) {
            ++j;
        }
        std::size_t best = hw.size();
        std::int64_t best_dt = tolerance + 1;
        const auto from = j > 0 ? j - 1 : 0;
        const auto to = std::min(hw.size(), j + 2);
        for (std::size_t k = from; k < to; ++k) {
            if (used[k]) {
                continue;
            }
            const auto dt = std::llabs(hw[k].monotonic_ns - pa.monotonic_ns);
            if (dt < best_dt) {
                best_dt = dt;
                best = k;
            }
        }
        if (best < hw.size() && best_dt <= tolerance) {
            used[best] = 1;
            xs.push_back(pa.value);
            ys.push_back(hw[best].value);
        }
    }
    r.pairs = xs.size();
    if (xs.size() < kMinPairs) {
        r.reason = "Cobertura temporal insuficiente após alinhamento";
        return r;
    }
    auto var_zero = [](const std::vector<double>& v) {
        const auto [mn, mx] = std::minmax_element(v.begin(), v.end());
        return *mx - *mn < 1e-12;
    };
    if (var_zero(xs) || var_zero(ys)) {
        r.reason = "Variância nula numa das séries";
        return r;
    }
    r.pearson = temporal::pearson(xs, ys);
    r.spearman = temporal::pearson(temporal::ranks(xs), temporal::ranks(ys));
    r.valid = true;
    const auto span = hw.empty() ? 0 : (hw.back().monotonic_ns - hw.front().monotonic_ns);
    r.coverage = span > 0 ? static_cast<double>(r.pairs) * 1e9 / static_cast<double>(span) : 0.0;
    const double step = (hw.size() > 1 && span > 0)
                            ? static_cast<double>(span) / (1e9 * static_cast<double>(hw.size() - 1))
                            : static_cast<double>(tolerance) / 1e9;
    temporal::apply_limited_lag(r, xs, ys, step);
    return r;
}

inline EvidenceItem evidence_delta(const MetricBand& band, const RegionStats& before, const RegionStats& during,
                                   std::int64_t event_ns) {
    EvidenceItem e;
    e.id = "ev." + band.id;
    e.metric = band.id;
    e.entity = band.entity;
    e.source = band.source;
    e.reference = before.median;
    e.observed = during.median;
    e.delta = during.median - before.median;
    e.relative = before.median != 0 ? e.delta / before.median : 0;
    e.timestamp_ns = event_ns;
    e.resolution_ns = band.resolution_ns;
    e.observations = during.n;
    e.available = during.n > 0;
    e.coverage = during.end_ns > during.start_ns
                     ? static_cast<double>(during.coverage_ns) / static_cast<double>(during.end_ns - during.start_ns)
                     : 0;
    if (band.rate) {
        e.limitation = "Taxa sobre o intervalo de coleta, não observação instantânea do frame.";
    }
    if (during.n <= 1) {
        e.limitation = (e.limitation.empty() ? "" : e.limitation + " ") +
                       "Amostra única: não trata como série independente.";
    }
    e.fact = band.id;
    return e;
}

inline Hypothesis make_h(std::string id, std::string title) {
    Hypothesis h;
    h.id = std::move(id);
    h.title = std::move(title);
    return h;
}

inline void finish(Hypothesis& h) {
    if (!h.contrary.empty() && !h.met.empty()) {
        h.support = Support::contradictory;
    } else if (h.met.size() >= 2 && h.contrary.empty() && h.missing.empty()) {
        h.support = Support::consistent;
    } else if (!h.met.empty() && h.contrary.empty()) {
        h.support = Support::partial;
    } else if (!h.met.empty()) {
        h.support = Support::partial;
    } else {
        h.support = Support::insufficient;
    }
}

inline const RegionStats* find_region(const std::vector<std::pair<std::string, RegionStats>>& rows,
                                      std::string_view id) {
    for (const auto& [k, v] : rows) {
        if (k == id) {
            return &v;
        }
    }
    return nullptr;
}

inline InvestigationResult investigate(const InvestigationQuery& q) {
    const auto t0 = std::chrono::steady_clock::now();
    InvestigationResult out;
    out.session_id = q.session_id;
    out.stream_id = q.stream_id;
    out.event_id = q.event_id;
    out.window_seconds = clamp_window(q.window_seconds);
    out.origin_ns = q.origin_ns;
    out.process = q.process;
    const auto W = static_cast<std::int64_t>(out.window_seconds) * kNs;
    const auto ev0 = static_cast<std::int64_t>(q.event.start);
    const auto ev1 = static_cast<std::int64_t>(std::max(q.event.end, q.event.start + 1));
    out.before_start = ev0 - W;
    out.after_end = ev1 + W;
    out.posterior_complete = q.future_complete;
    out.preliminary = !q.future_complete;
    if (!q.clocks_aligned) {
        out.limitations.emplace_back("Relógios não coincidem; alinhamento recusado.");
        out.cost_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return out;
    }

    const auto ft_all = frame_points(q.frames, out.before_start, out.after_end);
    out.frames_before = region_of(ft_all, out.before_start, ev0, true);
    out.frames_event = region_of(ft_all, ev0, ev1, true);
    out.frames_after = region_of(ft_all, ev1, out.after_end, q.future_complete);
    if (out.frames_before.n < 3) {
        out.limitations.emplace_back("Referência anterior com poucas observações de frametime.");
    }
    if (!q.future_complete) {
        out.limitations.emplace_back("Contexto posterior incompleto. Não é recuperação confirmada.");
    }
    if (q.capture_loss || q.event.kind == FrameEvent::loss) {
        out.limitations.emplace_back("Perda de captura: irregularidade de pacing não é inferida.");
    }
    out.limitations.emplace_back("Correlação não é causalidade.");
    out.limitations.emplace_back(q.clock_note);

    ChartSeries ft;
    ft.id = "frametime.ms";
    ft.unit = "ms";
    ft.points = ft_all;
    ft.resolution_ns = 0;
    out.charts.push_back(std::move(ft));

    std::vector<std::pair<std::string, RegionStats>> during_hw;
    for (const auto& band : q.metrics) {
        ChartSeries c;
        c.id = band.id;
        c.unit = band.unit;
        c.rate = band.rate;
        c.resolution_ns = band.resolution_ns ? band.resolution_ns : median_step(band.points);
        c.points = band.points;
        if (band.rate) {
            c.limitation = "Taxa no intervalo de coleta.";
        }
        if (c.resolution_ns > 250'000'000 && (ev1 - ev0) < c.resolution_ns) {
            c.limitation = (c.limitation.empty() ? "" : c.limitation + " ") +
                           "Resolução insuficiente para o evento.";
            out.limitations.emplace_back(band.id + ": resolução maior que o evento.");
        }
        out.charts.push_back(std::move(c));

        const auto before = region_of(band.points, out.before_start, ev0, true);
        const auto during = region_of(band.points, ev0, ev1, true);
        const auto after = region_of(band.points, ev1, out.after_end, q.future_complete);
        during_hw.emplace_back(band.id, during);
        auto evd = evidence_delta(band, before, during, ev0);
        evd.favorable = std::abs(evd.relative) >= 0.15 && during.n >= 2 && before.n >= 2;
        evd.interpretation = evd.favorable ? "Variação coincidente com o evento." : "Variação fraca ou amostra curta.";
        out.evidence.push_back(std::move(evd));

        if (band.points.size() >= kMinPairs && ft_all.size() >= kMinPairs) {
            auto assoc = associate(band.id, ft_all, band.points, std::max(c.resolution_ns, std::int64_t{250'000'000}));
            if (assoc.valid) {
                out.associations.push_back(std::move(assoc));
            }
        }
        (void)after;
    }

    const auto gpu = find_region(during_hw, "gpu.utilization");
    const auto cpu = find_region(during_hw, "cpu.utilization");
    const auto psi_cpu = find_region(during_hw, "cpu.pressure.some.avg10");
    const auto vram = find_region(during_hw, "vram.used_ratio");
    const auto ram = find_region(during_hw, "memory.used_ratio");
    const auto psi_mem = find_region(during_hw, "memory.pressure.some.avg10");
    const auto io = find_region(during_hw, "storage.read_bytes_per_s");
    const auto psi_io = find_region(during_hw, "storage.pressure.some.avg10");
    const auto temp = find_region(during_hw, "gpu.temperature");
    const auto freq = find_region(during_hw, "cpu.frequency");
    const auto gtt = find_region(during_hw, "gtt.used_ratio");

    auto gpu_h = make_h("gpu.limit", "Limitação de GPU");
    if (gpu && gpu->n >= 3 && gpu->median >= 90 && out.frames_event.n >= 3 && out.frames_before.n >= 3 &&
        out.frames_event.median > out.frames_before.median * 1.2) {
        gpu_h.met.emplace_back("Utilização de GPU elevada na região do evento");
        gpu_h.met.emplace_back("Frametime acima da referência anterior");
        gpu_h.observation = "GPU e frametime coincidem na janela.";
        gpu_h.interpretation = "Compatível com limitação de GPU. Utilização isolada não basta.";
    } else {
        if (!gpu || gpu->n < 3) {
            gpu_h.missing.emplace_back("Série de GPU insuficiente");
        } else if (gpu->median >= 90 && out.frames_event.n >= 3 && out.frames_before.n >= 3 &&
                   out.frames_event.median <= out.frames_before.median * 1.05) {
            gpu_h.met.emplace_back("Utilização de GPU elevada");
            gpu_h.contrary.emplace_back("Frametime não acompanhou a utilização");
        } else if (gpu->median < 90) {
            gpu_h.missing.emplace_back("Utilização de GPU não sustentada");
        }
        gpu_h.observation = "Critérios de GPU incompletos.";
        gpu_h.interpretation = "Não afirma gargalo.";
    }
    finish(gpu_h);
    out.hypotheses.push_back(std::move(gpu_h));

    auto cpu_h = make_h("cpu.pressure", "Pressão de CPU");
    const bool cpu_hot = cpu && cpu->n >= 3 && cpu->median >= 70;
    const bool psi_hot = psi_cpu && psi_cpu->n >= 2 && psi_cpu->median >= 8;
    if ((cpu_hot || psi_hot) && out.frames_event.n >= 3 && out.frames_before.n >= 3 &&
        out.frames_event.median > out.frames_before.median * 1.15) {
        if (cpu_hot) {
            cpu_h.met.emplace_back("Utilização global elevada");
        }
        if (psi_hot) {
            cpu_h.met.emplace_back("PSI some elevado");
        }
        cpu_h.met.emplace_back("Frametime acima da referência");
        cpu_h.missing.emplace_back("Utilização por núcleo não está nesta investigação");
        cpu_h.observation = "CPU coincidente com o evento.";
        cpu_h.interpretation = "Pressão possível. Não depende só do busy global.";
    } else {
        cpu_h.missing.emplace_back("Busy global, PSI ou frametime");
        cpu_h.observation = "Sem pressão de CPU comprovada nesta janela.";
        cpu_h.interpretation = "Inconclusivo.";
    }
    finish(cpu_h);
    out.hypotheses.push_back(std::move(cpu_h));

    auto vram_h = make_h("vram.pressure", "Pressão de VRAM");
    if (vram && vram->n >= 2 && vram->median >= 80) {
        vram_h.met.emplace_back("Ocupação de VRAM elevada");
        vram_h.missing.emplace_back("Paginação gráfica não observada");
        if (gtt && gtt->median >= 50) {
            vram_h.met.emplace_back("GTT também elevado");
        }
        vram_h.observation = "Ocupação alta de framebuffer.";
        vram_h.interpretation = "Não comprova falta de memória gráfica nem paging.";
    } else {
        vram_h.missing.emplace_back("Ocupação de VRAM");
        vram_h.observation = "VRAM não indica pressão.";
        vram_h.interpretation = "Inconclusivo.";
    }
    finish(vram_h);
    out.hypotheses.push_back(std::move(vram_h));

    auto ram_h = make_h("ram.pressure", "Pressão de RAM");
    if (ram && ram->n >= 2 && ram->median >= 85) {
        ram_h.met.emplace_back("Memória usada elevada (MemAvailable)");
        if (psi_mem && psi_mem->median >= 5) {
            ram_h.met.emplace_back("PSI de memória");
        } else {
            ram_h.missing.emplace_back("PSI / faults / swap-in");
        }
        ram_h.observation = "Pouca memória disponível.";
        ram_h.interpretation = "Cache de ficheiros não é desperdício.";
    } else {
        ram_h.missing.emplace_back("used_ratio ou PSI");
        ram_h.observation = "RAM sem evidência de pressão.";
        ram_h.interpretation = "Inconclusivo.";
    }
    finish(ram_h);
    out.hypotheses.push_back(std::move(ram_h));

    auto io_h = make_h("storage.pressure", "Pressão de armazenamento");
    if ((io && io->n >= 2 && io->median > 80e6) || (psi_io && psi_io->n >= 2 && psi_io->median >= 5)) {
        if (io && io->median > 80e6) {
            io_h.met.emplace_back("Throughput elevado");
        }
        if (psi_io && psi_io->median >= 5) {
            io_h.met.emplace_back("PSI I/O");
        }
        io_h.missing.emplace_back("Atribuição ao processo do jogo");
        io_h.observation = "I/O coincidente.";
        io_h.interpretation = "Não atribui toda a atividade do dispositivo ao jogo.";
    } else {
        io_h.missing.emplace_back("Throughput ou PSI");
        io_h.observation = "Armazenamento sem evidência nesta janela.";
        io_h.interpretation = "Inconclusivo.";
    }
    finish(io_h);
    out.hypotheses.push_back(std::move(io_h));

    auto th_h = make_h("thermal.power", "Limitação térmica ou energética");
    if (temp && temp->n >= 2 && temp->median >= 80 && freq && freq->n >= 2 && freq->median < 2200 && cpu &&
        cpu->median > 40) {
        th_h.met.emplace_back("Temperatura elevada");
        th_h.met.emplace_back("Frequência baixa sob carga");
        th_h.observation = "Temperatura e frequência coincidem.";
        th_h.interpretation = "Não afirma throttling só porque a temperatura subiu.";
    } else {
        if (temp && temp->median >= 80) {
            th_h.met.emplace_back("Temperatura elevada");
            th_h.contrary.emplace_back("Sem queda de frequência comprovada");
        }
        th_h.missing.emplace_back("Indicador de limitação do hardware");
        th_h.observation = "Sem evidência conjunta de limite térmico.";
        th_h.interpretation = "Temperatura isolada não é throttling.";
    }
    finish(th_h);
    out.hypotheses.push_back(std::move(th_h));

    auto proc_h = make_h("process.interference", "Interferência de processos");
    if (q.process && q.process->confirmed) {
        proc_h.met.emplace_back("PID e starttime conferidos");
        proc_h.observation = q.process->name;
        proc_h.interpretation = "Associação ao produtor, não a todos os processos do sistema.";
        proc_h.missing.emplace_back("I/O e CPU de concorrentes na mesma janela");
    } else {
        proc_h.missing.emplace_back("Identidade PID+starttime validada");
        proc_h.observation = "Métricas globais; produtor não associado.";
        proc_h.interpretation = q.process ? q.process->limitation : "Sem processo.";
        if (q.process) {
            proc_h.missing.push_back(q.process->limitation);
        }
    }
    finish(proc_h);
    out.hypotheses.push_back(std::move(proc_h));

    auto load_h = make_h("loading.shaders", "Carregamento ou shaders");
    load_h.missing.emplace_back("Sinal da aplicação ou do driver");
    load_h.missing.emplace_back("Atividade de CPU e disco não prova compilação de shaders");
    load_h.observation = "Hipótese exploratória.";
    load_h.interpretation = "Não afirma compilação de shaders.";
    if (io && io->median > 80e6 && out.frames_event.median > 30) {
        load_h.met.emplace_back("I/O e frametime altos coincidentes");
    }
    finish(load_h);
    out.hypotheses.push_back(std::move(load_h));

    auto pace_h = make_h("pacing.irregular", "Frame pacing irregular");
    if (q.event.kind == FrameEvent::loss || q.capture_loss) {
        pace_h.met.emplace_back("Evento de perda ou lacuna");
        pace_h.contrary.emplace_back("Perda de captura, não pacing do jogo");
        pace_h.observation = "Lacuna de captura.";
        pace_h.interpretation = "Não é irregularidade do jogo.";
    } else if (out.frames_event.n >= 8 && out.frames_event.max > out.frames_event.median * 3) {
        pace_h.met.emplace_back("Distribuição com cauda longa na região");
        pace_h.observation = "Intervalos heterogéneos.";
        pace_h.interpretation = "Pacing irregular possível.";
    } else {
        pace_h.missing.emplace_back("Sequência longa o suficiente");
        pace_h.observation = "Sem evidência de pacing.";
        pace_h.interpretation = "Inconclusivo.";
    }
    finish(pace_h);
    out.hypotheses.push_back(std::move(pace_h));

    auto cap_h = make_h("cadence.limited", "Cadência limitada");
    if (out.frames_before.n >= 16) {
        const auto fps = out.frames_before.mean > 0 ? 1000.0 / out.frames_before.mean : 0;
        const double caps[] = {30, 60, 72, 120, 144, 165, 240};
        bool near = false;
        for (double c : caps) {
            if (std::abs(fps - c) < 2.0) {
                near = true;
            }
        }
        if (near && out.frames_before.max - out.frames_before.min < out.frames_before.median * 0.25) {
            cap_h.met.emplace_back("Cadência estável próxima de um limite comum");
            cap_h.observation = "Padrão compatível com limitador.";
            cap_h.interpretation = "Não afirma VSync.";
        } else {
            cap_h.missing.emplace_back("Estabilidade junto a um limite conhecido");
            cap_h.observation = "Cadência não identifica limitador.";
            cap_h.interpretation = "Não afirma VSync.";
        }
    } else {
        cap_h.missing.emplace_back("Referência anterior curta");
        cap_h.observation = "Sem cadência identificável.";
        cap_h.interpretation = "Não afirma VSync.";
    }
    finish(cap_h);
    out.hypotheses.push_back(std::move(cap_h));

    bool any = false;
    for (const auto& h : out.hypotheses) {
        if (h.support == Support::consistent || h.support == Support::partial) {
            any = true;
        }
    }
    if (!any) {
        out.limitations.emplace_back("Nenhuma hipótese com evidências suficientes. Resultado inconclusivo.");
    }
    out.cost_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return out;
}

struct DemoBundle {
    InvestigationQuery query;
    std::string scene;
};

inline MetricBand band(std::string id, std::string unit, bool rate, std::int64_t res) {
    MetricBand b;
    b.id = std::move(id);
    b.unit = std::move(unit);
    b.rate = rate;
    b.resolution_ns = res;
    return b;
}

inline void push_hz(MetricBand& b, std::int64_t t0, std::int64_t t1, std::int64_t step, auto fn) {
    for (auto t = t0; t < t1; t += step) {
        b.points.push_back({t, fn(t)});
    }
}

inline DemoBundle demo_bundle(std::string_view scene, std::int64_t origin = kNs) {
    DemoBundle out;
    out.scene = std::string(scene);
    auto& q = out.query;
    q.session_id = "demo";
    q.stream_id = "1/1/1/1/1/1";
    q.event_id = std::string(scene);
    q.origin_ns = origin;
    q.window_seconds = 5;
    q.clocks_aligned = true;
    q.future_complete = scene != "incomplete";
    q.capture_loss = scene == "loss";
    const auto mid = origin + 20 * kNs;
    q.event.start = static_cast<std::uint64_t>(mid);
    q.event.end = static_cast<std::uint64_t>(mid + kNs);
    q.event.kind = scene == "loss" ? FrameEvent::loss : scene == "gap" ? FrameEvent::gap : FrameEvent::spike;
    q.event.peak_ms = 40;
    q.event.reference_ms = 16.7;
    const auto from = mid - 12 * kNs;
    const auto to = mid + 12 * kNs;
    for (auto t = from; t < to; t += 16'666'667) {
        FrameInterval f;
        f.end_ns = static_cast<std::uint64_t>(t);
        f.interval_ns = 16'666'667;
        if (t >= mid && t < mid + kNs && scene != "contradictory") {
            f.interval_ns = scene == "spurious" ? 40'000'000 : 33'000'000;
        }
        if (scene == "loss" && t >= mid && t < mid + kNs) {
            f.boundary = true;
            f.interval_ns = 0;
        }
        q.frames.push_back(f);
    }
    const auto step = scene == "coarse" ? 2 * kNs : kNs / 4;
    auto gpu = band("gpu.utilization", "%", false, step);
    auto cpu = band("cpu.utilization", "%", false, step);
    auto freq = band("cpu.frequency", "MHz", false, step);
    auto ram = band("memory.used_ratio", "%", false, step);
    auto vram = band("vram.used_ratio", "%", false, step);
    auto io = band("storage.read_bytes_per_s", "B/s", true, step);
    auto psi = band("cpu.pressure.some.avg10", "%", false, step);
    auto psi_io = band("storage.pressure.some.avg10", "%", false, step);
    auto psi_mem = band("memory.pressure.some.avg10", "%", false, step);
    auto temp = band("gpu.temperature", "°C", false, step);
    auto gtt = band("gtt.used_ratio", "%", false, step);
    push_hz(gpu, from, to, step, [&](std::int64_t t) {
        const bool hit = t >= mid && t < mid + kNs;
        if (scene == "gpu") {
            return hit ? 96.0 : 42.0;
        }
        if (scene == "contradictory") {
            return 96.0;
        }
        if (scene == "spurious") {
            return 40.0 + 8.0 * std::sin(static_cast<double>(t) / kNs);
        }
        return 40.0;
    });
    push_hz(cpu, from, to, step, [&](std::int64_t t) {
        const bool hit = t >= mid && t < mid + kNs;
        if (scene == "cpu") {
            return hit ? 88.0 : 22.0;
        }
        return 25.0;
    });
    push_hz(freq, from, to, step, [&](std::int64_t t) {
        if (scene == "thermal") {
            return (t >= mid && t < mid + kNs) ? 1800.0 : 4200.0;
        }
        return 3600.0;
    });
    push_hz(ram, from, to, step, [&](std::int64_t t) {
        if (scene == "memory") {
            return (t >= mid) ? 91.0 : 55.0;
        }
        return 48.0;
    });
    push_hz(vram, from, to, step, [&](std::int64_t t) {
        if (scene == "vram") {
            return (t >= mid) ? 92.0 : 50.0;
        }
        return 40.0;
    });
    push_hz(io, from, to, step, [&](std::int64_t t) {
        if (scene == "storage") {
            return (t >= mid && t < mid + kNs) ? 220e6 : 4e6;
        }
        return 2e6;
    });
    push_hz(psi, from, to, step, [&](std::int64_t t) {
        if (scene == "cpu") {
            return (t >= mid && t < mid + kNs) ? 12.0 : 1.0;
        }
        return 0.4;
    });
    push_hz(psi_io, from, to, step, [&](std::int64_t t) {
        if (scene == "storage") {
            return (t >= mid && t < mid + kNs) ? 9.0 : 0.2;
        }
        return 0.1;
    });
    push_hz(psi_mem, from, to, step, [&](std::int64_t t) {
        if (scene == "memory") {
            return (t >= mid) ? 7.0 : 0.2;
        }
        return 0.1;
    });
    push_hz(temp, from, to, step, [&](std::int64_t t) {
        if (scene == "thermal") {
            return (t >= mid) ? 86.0 : 62.0;
        }
        return 55.0;
    });
    push_hz(gtt, from, to, step, [&](std::int64_t) { return 10.0; });
    q.metrics = {gpu, cpu, freq, ram, vram, io, psi, psi_io, psi_mem, temp, gtt};
    if (scene == "process") {
        q.process = ProcessMatch{4242, 100, "demo.bin", true, {}};
    } else if (scene == "namespace") {
        q.process = ProcessMatch{4242, 100, "wine", false, "PID do namespace isolado não confere com o host."};
    }
    return out;
}

inline std::string demo_scene_for(int kind, std::uint64_t start_ns) {
    if (kind == FrameEvent::loss) {
        return "loss";
    }
    if (kind == FrameEvent::gap) {
        return "coarse";
    }
    static constexpr std::array<const char*, 12> names{
        "gpu",        "cpu",          "storage", "memory",      "vram",     "thermal",
        "none",       "contradictory", "spurious", "incomplete", "process", "namespace"};
    return names[(start_ns / kNs) % names.size()];
}

inline void attach_demo_metrics(InvestigationQuery& q, std::string_view scene) {
    auto bundled = demo_bundle(scene, q.origin_ns ? q.origin_ns : kNs);
    const auto shift = static_cast<std::int64_t>(q.event.start) - static_cast<std::int64_t>(bundled.query.event.start);
    q.metrics = std::move(bundled.query.metrics);
    for (auto& m : q.metrics) {
        for (auto& p : m.points) {
            p.monotonic_ns += shift;
        }
    }
    q.capture_loss = bundled.query.capture_loss || q.event.kind == FrameEvent::loss;
    if (scene == "incomplete") {
        q.future_complete = false;
    }
    if (bundled.query.process) {
        q.process = bundled.query.process;
    }
}

} // namespace perflens::frames
