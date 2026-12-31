#include "collectors/DemoProvider.hpp"
#include "collectors/linux/LinuxTelemetryProvider.hpp"
#include "core/Version.hpp"
#include "core/time/MonotonicClock.hpp"
#include "core/temporal/TemporalEngine.hpp"
#include "frames/Investigate.hpp"
#include "diagnostics/DiagnosticEngine.hpp"
#include "platform/linux/SystemIdentity.hpp"
#include "sessions/Comparison.hpp"
#include "scripting/Protocol.hpp"
#include "scripting/WorkerHost.hpp"
#include "sessions/Recorder.hpp"

#include <chrono>
#include <clocale>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>

int main() {
    std::cout << perflens::core::kAppDisplayName << " " << perflens::core::kAppVersion << "\n";
    setlocale(LC_ALL, "");
    {
        const char* hs = R"({"v":1,"id":"handshake","ok":true,"error":"no_new_privs+RLIMIT_AS/CPU/NOFILE/CORE/FSIZE+seccomp-bpf","line":0,"ms":0,"lua_bytes":0,"instructions":0,"timeout":false,"isolated":true,"warnings":[],"diagnostics":[],"metrics":[]})";
        const auto decoded = perflens::scripting::decode_response(hs);
        std::cout << "  json_handshake " << (decoded && decoded->ok && decoded->isolated ? "ok" : "FAIL")
                  << " locale=" << (setlocale(LC_NUMERIC, nullptr) ? setlocale(LC_NUMERIC, nullptr) : "?")
                  << "\n";
        std::string worker = "perflens-lua-worker";
        std::error_code ec;
        const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
        if (!ec) {
            worker = perflens::scripting::resolve_worker_binary(self.parent_path().string(), self.string());
        }
        perflens::scripting::WorkerHost host;
        host.set_binary(worker);
        const bool probed = host.probe();
        std::cout << "  worker_probe ok=" << probed << " isolated=" << host.isolation_ok()
                  << " detail=" << host.isolation_detail() << "\n";
        if (probed) {
            perflens::scripting::IpcRequest req;
            req.id = "t1";
            req.op = "validate";
            req.code = "return { evaluate = function(ctx) return nil end }";
            const auto res = host.call(req, 100);
            std::cout << "  worker_validate ok=" << res.ok << " err=" << res.error << " ms=" << res.ms << "\n";
            host.terminate();
        }
    }

    perflens::collectors::LinuxTelemetryProvider linux;
    auto first = linux.collect();
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    auto second = linux.collect();

    const auto print = [](const perflens::core::TelemetrySnapshot& snap, const char* id) {
        const auto* sample = perflens::core::find_sample(snap, id);
        std::cout << "  " << id << " status=";
        if (!sample) {
            std::cout << "missing\n";
            return;
        }
        std::cout << perflens::core::to_string(sample->status);
        if (sample->has_value()) {
            std::cout << " value=" << sample->value << " " << sample->unit;
        } else {
            std::cout << " reason=" << sample->unavailable_reason;
        }
        std::cout << "\n";
    };

    std::cout << "linux samples=" << second.samples.size() << " processes=" << second.processes.size()
              << " storage=" << second.storage.size() << " net=" << second.network.size()
              << " sensors=" << second.sensors.size() << "\n";
    print(first, "cpu.utilization");
    print(second, "cpu.utilization");
    print(second, "memory.used_ratio");
    print(second, "gpu.utilization");
    print(second, "vram.used_ratio");
    print(second, "storage.read_bytes_per_s");
    print(second, "network.rx_bytes_per_s");
    print(second, "cpu.governor");
    print(second, "cpu.epp");
    print(second, "cpu.temperature.package");
    print(second, "cpu.energy.package_watts");
    print(second, "cpu.pressure.some.avg10");
    print(second, "cpu.context_switches_per_s");
    print(second, "gpu.power.limit");
    print(second, "gtt.used_ratio");
    print(second, "gpu.pcie.speed");
    print(second, "gpu.pcie.width");
    print(second, "memory.zram.total_bytes");
    print(second, "memory.zswap.enabled");
    print(second, "memory.pressure.full.avg10");
    print(second, "storage.pressure.some.avg10");
    print(second, "network.tcp.retrans_per_s");
    std::cout << "  collect_ms=" << second.stats.total_duration_ms
              << " self_cpu=" << (second.stats.self_cpu_available ? second.stats.self_cpu_percent : -1)
              << " self_rss=" << (second.stats.self_rss_available ? second.stats.self_rss_bytes : -1)
              << " self_pss=" << (second.stats.self_pss_available ? second.stats.self_pss_bytes : -1)
              << "\n";
    {
        const auto clocks = perflens::core::check_clock_domain();
        std::cout << "  clock_domain same=" << clocks.same_domain
                  << " spread_ns=" << clocks.spread_ns
                  << " gettime=" << clocks.clock_gettime_ns
                  << " steady=[" << clocks.steady_before_ns << "," << clocks.steady_after_ns << "]\n";
        if (!clocks.same_domain) {
            std::cout << "  clock_domain FAIL\n";
        }
    }
    {
        linux.set_graphic_profile(true);
        const auto g0 = linux.collect();
        const auto g1 = linux.collect();
        const auto* cpu0 = perflens::core::find_sample(g0, "cpu.utilization");
        const auto* cpu1 = perflens::core::find_sample(g1, "cpu.utilization");
        const auto* mem1 = perflens::core::find_sample(g1, "memory.used_ratio");
        std::cout << "  graphic cpu0="
                  << (cpu0 ? std::string(perflens::core::to_string(cpu0->freshness)) : "missing")
                  << " cpu1=" << (cpu1 ? std::string(perflens::core::to_string(cpu1->freshness)) : "missing")
                  << " mem1=" << (mem1 ? std::string(perflens::core::to_string(mem1->freshness)) : "missing")
                  << "\n";
        linux.set_graphic_profile(false);
    }
    for (const auto& t : second.stats.collectors) {
        std::cout << "  collector " << t.id << " ran=" << t.ran << " ms=" << t.duration_ms
                  << " failures=" << t.read_failures << "\n";
    }

    perflens::temporal::TemporalEngine engine;
    for (int i = 0; i < 8; ++i) {
        auto snap = linux.collect();
        engine.ingest(snap);
        std::this_thread::sleep_for(std::chrono::milliseconds{50});
    }
    std::cout << "  engine_ms=" << engine.engine_ms() << " stored=" << engine.stored_samples()
              << " events=" << engine.events().size() << " deferred=" << engine.deferred() << "\n";
    for (const auto& disk : second.storage) {
        if (disk.kind == "disk") {
            std::cout << "  disk " << disk.id << " model=" << disk.model
                      << " temp=" << (disk.temperature_available ? disk.temperature_c : -1)
                      << " queue=" << disk.queue_depth << " busy%=" << disk.busy_ratio << "\n";
        }
    }

    {
        const auto gpu = perflens::frames::investigate(perflens::frames::demo_bundle("gpu").query);
        std::cout << "  frame_correlation gpu_support=";
        for (const auto& h : gpu.hypotheses) {
            if (h.id == "gpu.limit") {
                std::cout << perflens::frames::to_string(h.support);
            }
        }
        std::cout << "\n";
    }

    perflens::collectors::DemoProvider demo;
    const auto demo_snap = demo.collect();
    std::cout << "demo demonstration=" << demo_snap.capabilities.demonstration << "\n";

    perflens::diagnostics::DiagnosticEngine lua_engine(true);
    perflens::temporal::TemporalEngine demo_engine;
    for (int i = 0; i < 12; ++i) {
        auto snap = demo.collect();
        demo_engine.ingest(snap);
        lua_engine.evaluate(snap, demo_engine);
        std::this_thread::sleep_for(std::chrono::milliseconds{20});
    }
    std::cout << "  lua_rules=" << lua_engine.rule_count()
              << " lua_ms=" << lua_engine.stats().total_ms
              << " produced=" << lua_engine.stats().produced
              << " failed=" << lua_engine.stats().failed
              << " records=" << lua_engine.records().size() << "\n";
    for (const auto& rec : lua_engine.records()) {
        std::cout << "  diag " << rec.rule_id << " entity=" << rec.entity
                  << " life=" << perflens::diagnostics::to_string(rec.life) << " title=" << rec.title << "\n";
    }

    setenv("XDG_DATA_HOME", "/tmp/perflens-c06-check", 1);
    perflens::sessions::Recorder rec(true);
    std::string err;
    rec.open(err);
    auto ident = perflens::platform::linuxos::read_system_identity();
    auto snap0 = demo.collect();
    rec.start("fixture-a", "sintético", {}, snap0, ident, "check", lua_engine.rule_manifest(), 1000, err);
    perflens::temporal::TemporalEngine rec_engine;
    for (int i = 0; i < 24; ++i) {
        auto snap = demo.collect();
        rec_engine.ingest(snap);
        lua_engine.evaluate(snap, rec_engine);
        rec.ingest(snap, lua_engine.records(), rec_engine.events());
        std::this_thread::sleep_for(std::chrono::milliseconds{40});
    }
    rec.add_marker({.kind = "workload_start", .title = "Início sintético", .rel_ns = 0});
    rec.stop();
    std::this_thread::sleep_for(std::chrono::milliseconds{400});
    const auto listed = rec.store().list();
    std::cout << "  sessions=" << listed.size() << " exclusive=" << rec.exclusive()
              << " dropped=" << rec.stats().dropped << " db=" << rec.stats().db_bytes << "\n";
    if (!listed.empty()) {
        std::cout << "  session0 " << listed[0].name << " state=" << listed[0].state
                  << " samples=" << listed[0].sample_count << " origin=" << listed[0].origin << "\n";
    }
    return 0;
}
