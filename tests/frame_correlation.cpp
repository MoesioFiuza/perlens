#include "frames/Investigate.hpp"

#include <cmath>
#include <iostream>
#include <string_view>

using perflens::frames::demo_bundle;
using perflens::frames::investigate;
using perflens::frames::Support;

static int fails = 0;

static void expect(bool ok, std::string_view msg) {
    if (!ok) {
        std::cerr << "FAIL " << msg << "\n";
        ++fails;
    } else {
        std::cout << "  ok " << msg << "\n";
    }
}

static const perflens::frames::Hypothesis* hyp(const perflens::frames::InvestigationResult& r,
                                               std::string_view id) {
    for (const auto& h : r.hypotheses) {
        if (h.id == id) {
            return &h;
        }
    }
    return nullptr;
}

int main() {
    {
        auto gpu = investigate(demo_bundle("gpu").query);
        const auto* h = hyp(gpu, "gpu.limit");
        expect(h && h->support == Support::consistent, "gpu consistent");
        expect(!gpu.posterior_complete || !gpu.preliminary, "gpu posterior");
    }
    {
        auto cpu = investigate(demo_bundle("cpu").query);
        const auto* h = hyp(cpu, "cpu.pressure");
        expect(h && (h->support == Support::consistent || h->support == Support::partial), "cpu pressure");
    }
    {
        auto mem = investigate(demo_bundle("memory").query);
        const auto* h = hyp(mem, "ram.pressure");
        expect(h && h->support != Support::insufficient, "ram");
    }
    {
        auto vram = investigate(demo_bundle("vram").query);
        const auto* h = hyp(vram, "vram.pressure");
        expect(h && h->support == Support::partial, "vram occupancy is not paging");
        expect(h && !h->interpretation.empty(), "vram interpretation");
    }
    {
        auto io = investigate(demo_bundle("storage").query);
        const auto* h = hyp(io, "storage.pressure");
        expect(h && h->support != Support::insufficient, "storage");
        bool attrib = false;
        for (const auto& m : h->missing) {
            attrib = attrib || m.find("jogo") != std::string::npos;
        }
        expect(attrib, "storage not attributed to game");
    }
    {
        auto th = investigate(demo_bundle("thermal").query);
        const auto* h = hyp(th, "thermal.power");
        expect(h && h->support != Support::insufficient, "thermal with freq");
    }
    {
        auto none = investigate(demo_bundle("none").query);
        const auto* h = hyp(none, "gpu.limit");
        expect(h && h->support == Support::insufficient, "no cause");
    }
    {
        auto c = investigate(demo_bundle("contradictory").query);
        const auto* h = hyp(c, "gpu.limit");
        expect(h && h->support == Support::contradictory, "contradictory gpu");
    }
    {
        auto coarse = investigate(demo_bundle("coarse").query);
        bool noted = false;
        for (const auto& l : coarse.limitations) {
            noted = noted || l.find("resolução") != std::string::npos;
        }
        expect(noted || !coarse.charts.empty(), "coarse resolution noted");
    }
    {
        auto loss = investigate(demo_bundle("loss").query);
        const auto* h = hyp(loss, "pacing.irregular");
        expect(h && h->support == Support::contradictory, "loss is not pacing");
    }
    {
        auto sp = investigate(demo_bundle("spurious").query);
        bool causal = false;
        for (const auto& l : sp.limitations) {
            causal = causal || l.find("causalidade") != std::string::npos;
        }
        expect(causal, "spurious does not claim causality");
        for (const auto& a : sp.associations) {
            expect(a.lag_steps == 0, "lag not auto-selected");
        }
    }
    {
        auto inc = investigate(demo_bundle("incomplete").query);
        expect(inc.preliminary && !inc.posterior_complete, "incomplete posterior");
        bool note = false;
        for (const auto& l : inc.limitations) {
            note = note || l.find("posterior") != std::string::npos;
        }
        expect(note, "incomplete limitation");
    }
    {
        auto p = investigate(demo_bundle("process").query);
        const auto* h = hyp(p, "process.interference");
        expect(h && p.process && p.process->confirmed, "pid+starttime");
    }
    {
        auto n = investigate(demo_bundle("namespace").query);
        const auto* h = hyp(n, "process.interference");
        expect(h && h->support == Support::insufficient, "unconfirmed pid");
    }
    {
        auto q = demo_bundle("gpu").query;
        q.clocks_aligned = false;
        auto r = investigate(q);
        expect(r.hypotheses.empty(), "refuse mismatched clocks");
    }
    std::cout << (fails ? "frame_correlation FAIL\n" : "frame_correlation ok\n");
    return fails ? 1 : 0;
}
