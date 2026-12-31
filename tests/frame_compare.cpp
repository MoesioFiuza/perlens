#include "sessions/FrameCompare.hpp"

#include <cmath>
#include <iostream>
#include <string_view>

static int fails = 0;

static void expect(bool ok, std::string_view msg) {
    if (!ok) {
        std::cerr << "FAIL " << msg << "\n";
        ++fails;
    } else {
        std::cout << "  ok " << msg << "\n";
    }
}

static const perflens::sessions::MetricPair* metric(const perflens::sessions::FrameCompareResult& r,
                                                    std::string_view id) {
    for (const auto& m : r.metrics) {
        if (m.id == id) {
            return &m;
        }
    }
    return nullptr;
}

static bool has_finding(const perflens::sessions::FrameCompareResult& r, std::string_view s) {
    for (const auto& f : r.findings) {
        if (f == s) {
            return true;
        }
    }
    return false;
}

int main() {
    using perflens::sessions::demo_frame_compare;
    {
        const auto r = demo_frame_compare("fps_gain");
        expect(r.ok, "fps_gain ok");
        const auto* fps = metric(r, "fps.mean");
        expect(fps && fps->a && fps->b && *fps->b > *fps->a, "fps B > A");
        expect(has_finding(r, "FPS observado aumentou"), "finding fps");
        expect(r.histogram.density_a.size() == r.histogram.density_b.size(), "bins partilhados");
        double sa = 0, sb = 0;
        for (auto x : r.histogram.density_a) sa += x;
        for (auto x : r.histogram.density_b) sb += x;
        expect(std::abs(sa - 1.0) < 1e-6 && std::abs(sb - 1.0) < 1e-6, "histograma normalizado");
    }
    {
        const auto r = demo_frame_compare("fps_p99_worse");
        expect(has_finding(r, "FPS observado aumentou"), "fps up");
        expect(has_finding(r, "P99 de frametime aumentou") || has_finding(r, "Resultado inconclusivo"),
               "p99 trade-off");
        expect(has_finding(r, "Resultado inconclusivo"), "inconclusivo");
    }
    {
        const auto r = demo_frame_compare("energy_down");
        expect(has_finding(r, "Consumo energético da GPU diminuiu"), "energia");
        const auto* e = metric(r, "gpu.energy");
        expect(e && e->a && e->b && *e->b < *e->a, "energia B < A");
        expect(r.a.gpu_power.source == "gpu.power", "fonte GPU");
    }
    {
        const auto r = demo_frame_compare("fg_declared");
        expect(r.mixed_semantics, "fg mixed");
        bool warned = false;
        for (const auto& l : r.limitations) {
            if (l.find("FG") != std::string::npos) warned = true;
        }
        expect(warned, "aviso FG");
        const auto* fps = metric(r, "fps.mean");
        expect(fps && fps->b && *fps->b > 100.0, "FPS observado não é original/FG");
    }
    {
        const auto r = demo_frame_compare("thin_coverage");
        expect(has_finding(r, "Cobertura insuficiente"), "cobertura");
    }
    {
        const auto r = demo_frame_compare("losses");
        const auto* l = metric(r, "losses");
        expect(l && l->b && *l->b > 0, "perdas B");
        expect(r.b.frametime.n == static_cast<std::size_t>(r.b.presentations), "perdas fora do frametime");
    }
    {
        const auto r = demo_frame_compare("duration_mismatch");
        expect(r.ok && r.a.presentations != r.b.presentations, "durações distintas");
    }
    {
        const auto r = demo_frame_compare("dual_stream");
        bool diff = false;
        for (const auto& c : r.comparability) {
            if (c.field == "stream" && c.status == "different") diff = true;
        }
        expect(diff, "streams diferentes");
    }
    {
        const auto r = demo_frame_compare("no_power");
        expect(!r.a.gpu_power.mean_w && !r.b.gpu_power.mean_w, "sem potência");
        bool lim = false;
        for (const auto& l : r.limitations) {
            if (l.find("energ") != std::string::npos) lim = true;
        }
        expect(lim, "limitação energética");
    }
    {
        const auto r = demo_frame_compare("unknown_cfg");
        int unknown = 0;
        for (const auto& c : r.comparability) {
            if (c.status == "unknown") ++unknown;
        }
        expect(unknown > 0, "config desconhecida");
    }
    {
        std::vector<std::uint64_t> iv(50, 16'670'000);
        perflens::sessions::FrameSideStats s;
        fill_side_from_intervals(s, iv, 0);
        expect(s.frametime.n == 50, "n");
        expect(std::abs(s.frametime.fps - 1000.0 / s.frametime.mean) < 1e-9, "fps = 1000/mean");
        const auto json = frame_compare_json(demo_frame_compare("fps_gain"));
        expect(json.find(perflens::sessions::kFrameCompareMethod) != std::string::npos, "json com metodologia versionada");
        const auto csv = frame_compare_csv(demo_frame_compare("fps_gain"));
        expect(csv.find("fps.mean") != std::string::npos, "csv");
    }
    if (fails) {
        std::cerr << fails << " falhas\n";
        return 1;
    }
    std::cout << "frame-compare: ok\n";
    return 0;
}
