#include "DemoProvider.hpp"
#include "SampleFactory.hpp"

#include <chrono>
#include <cmath>

namespace perflens::collectors {
namespace {

core::MetricSample sample(std::string id,
                          double value,
                          std::string unit,
                          std::string source,
                          std::chrono::steady_clock::time_point mono,
                          std::chrono::system_clock::time_point wall) {
    core::MetricSample s;
    s.id = std::move(id);
    s.value = value;
    s.unit = std::move(unit);
    s.source = std::move(source);
    s.status = core::MetricStatus::Available;
    s.monotonic_ts = mono;
    s.wall_ts = wall;
    return s;
}

double wave(double t, double offset, double min, double max) {
    const double n = 0.5 + 0.5 * std::sin(t * 0.35 + offset);
    return min + n * (max - min);
}

} // namespace

DemoProvider::DemoProvider() = default;

core::CollectorCapabilities DemoProvider::capabilities() const {
    core::CollectorCapabilities caps;
    caps.provider_id = "demo";
    caps.provider_label = "Provedor de demonstração";
    caps.demonstration = true;
    caps.read_only = true;
    caps.requires_privileges = false;
    caps.implemented_groups = {"cpu", "gpu", "memory", "storage", "network", "processes", "sensors"};
    return caps;
}

core::TelemetrySnapshot DemoProvider::collect() {
    ++tick_;
    const auto mono = std::chrono::steady_clock::now();
    const auto wall = std::chrono::system_clock::now();
    const double t = static_cast<double>(tick_);

    core::TelemetrySnapshot snapshot;
    snapshot.monotonic_ts = mono;
    snapshot.wall_ts = wall;
    snapshot.capabilities = capabilities();
    snapshot.collection_state = "demo";
    snapshot.collection_detail = "Demonstração";

    core::TopologyNode package;
    package.id = "package-0";
    package.kind = core::TopologyKind::Package;
    package.label = "Pacote 0";
    package.logical_index = 0;

    for (int ccd = 0; ccd < 2; ++ccd) {
        core::TopologyNode die;
        die.id = "ccd-" + std::to_string(ccd);
        die.kind = core::TopologyKind::Ccd;
        die.label = "CCD " + std::to_string(ccd);
        die.logical_index = ccd;
        for (int core = 0; core < 4; ++core) {
            core::TopologyNode c;
            c.id = "core-" + std::to_string(ccd * 4 + core);
            c.kind = core::TopologyKind::Core;
            c.label = "Núcleo " + std::to_string(ccd * 4 + core);
            c.logical_index = ccd * 4 + core;
            for (int th = 0; th < 2; ++th) {
                core::TopologyNode thread;
                thread.id = "thread-" + std::to_string(c.logical_index * 2 + th);
                thread.kind = core::TopologyKind::Thread;
                thread.label = "T" + std::to_string(th);
                thread.logical_index = c.logical_index * 2 + th;
                c.children.push_back(std::move(thread));
            }
            die.children.push_back(std::move(c));
        }
        package.children.push_back(std::move(die));
    }

    snapshot.topology.root.id = "machine";
    snapshot.topology.root.kind = core::TopologyKind::Machine;
    snapshot.topology.root.label = "Demonstração";
    snapshot.topology.root.children.push_back(std::move(package));

    snapshot.devices.push_back({"cpu-0", "cpu", "Processador de demonstração", "Demo", "", "Sintético"});
    snapshot.devices.push_back({"gpu-0", "gpu", "GPU de demonstração", "Demo", "", "Sintético"});

    const auto put = [&](core::MetricSample s) {
        snapshot.samples.emplace(s.id, s);
    };

    const int phase = static_cast<int>(tick_ % 180);
    double cpu = 22.0 + 6.0 * std::sin(t * 0.15);
    if (phase >= 25 && phase <= 32) {
        cpu = 92.0; // pico
    } else if (phase >= 80 && phase <= 140) {
        cpu = 58.0; // mudança sustentada
    }
    double gpu = 62.0 + 8.0 * std::sin(t * 0.12);
    if (phase >= 28 && phase <= 40) {
        gpu = 9.0; // queda defasada 3 s após o pico de CPU
    }
    double ram = 38.0 + 4.0 * std::sin(t * 0.08);
    if (phase >= 60 && phase <= 90) {
        ram = 38.0 + static_cast<double>(phase - 60); // pressão de memória
    }
    double io_psi = 0.2;
    double read_b = wave(t, 3.1, 2.0e6, 4.0e7);
    double disk_busy = 12.0;
    double disk_q = 0.4;
    if (phase >= 100 && phase <= 120) {
        io_psi = 22.0;
        read_b = 3.8e8;
        disk_busy = 96.0;
        disk_q = 8.2;
    }
    double freq = wave(t, 0.4, 3200.0, 4450.0);
    if (phase >= 80 && phase <= 92) {
        freq = 1850.0;
    }
    double tctl = wave(t, 0.5, 42.0, 68.0);
    if (phase >= 12 && phase <= 24) {
        tctl = 86.5;
    }
    double vram = wave(t, 2.8, 20.0, 64.0);
    if (phase >= 44 && phase <= 58) {
        vram = 88.0;
    }
    double retrans = 0.4;
    if (phase >= 130 && phase <= 148) {
        retrans = 6.5;
    }
    const bool cpu_gap = phase >= 150 && phase <= 153;

    if (!cpu_gap) {
        put(sample("cpu.utilization", cpu, "%", "demo", mono, wall));
    }
    put(sample("demo.correlated", cpu + 2.0, "%", "demo", mono, wall));
    put(sample("demo.uncorrelated", 50.0 + 40.0 * std::sin(t * 1.73), "%", "demo", mono, wall));
    put(sample("cpu.frequency", freq, "MHz", "demo", mono, wall));
    put(sample("gpu.utilization", gpu, "%", "demo", mono, wall));
    put(sample("gpu.temperature", wave(t, 1.6, 42.0, 74.0), "°C", "demo", mono, wall));
    put(sample("gpu.power", wave(t, 1.9, 40.0, 280.0), "W", "demo", mono, wall));
    put(sample("memory.used_ratio", ram, "%", "demo", mono, wall));
    put(sample("memory.used_bytes", wave(t, 2.2, 11.0, 18.5) * 1024.0 * 1024.0 * 1024.0, "B", "demo",
              mono, wall));
    put(sample("memory.swap_ratio", 2.5, "%", "demo", mono, wall));
    put(sample("vram.used_ratio", vram, "%", "demo", mono, wall));
    put(sample("vram.used_bytes", wave(t, 2.8, 2.5, 8.0) * 1024.0 * 1024.0 * 1024.0, "B", "demo",
              mono, wall));
    put(sample("storage.read_bytes_per_s", read_b, "B/s", "demo", mono, wall));
    put(sample("storage.write_bytes_per_s", wave(t, 3.4, 8.0e5, 1.8e8), "B/s", "demo", mono, wall));
    put(sample("network.rx_bytes_per_s", wave(t, 3.7, 1.2e5, 2.4e7), "B/s", "demo", mono, wall));
    put(sample("network.tx_bytes_per_s", wave(t, 4.0, 4.0e4, 8.0e6), "B/s", "demo", mono, wall));
    put(sample("cpu.time.user", wave(t, 0.2, 8.0, 40.0), "%", "demo", mono, wall));
    put(sample("cpu.time.system", wave(t, 0.3, 4.0, 18.0), "%", "demo", mono, wall));
    put(sample("cpu.time.idle", wave(t, 0.4, 40.0, 80.0), "%", "demo", mono, wall));
    put(sample("cpu.time.iowait", 1.2, "%", "demo", mono, wall));
    put(sample("cpu.time.nice", 0.4, "%", "demo", mono, wall));
    put(sample("cpu.time.irq", 0.3, "%", "demo", mono, wall));
    put(sample("cpu.time.softirq", 0.2, "%", "demo", mono, wall));
    put(sample("cpu.time.steal", 0.0, "%", "demo", mono, wall));
    put(sample("cpu.pressure.some.avg10", cpu >= 80.0 ? 18.0 : 1.2, "%", "demo", mono, wall));
    put(sample("memory.pressure.some.avg10", ram >= 70.0 ? 16.0 : 0.4, "%", "demo", mono, wall));
    put(sample("storage.pressure.some.avg10", io_psi, "%", "demo", mono, wall));
    put(sample("cpu.context_switches_per_s", wave(t, 0.7, 8000.0, 18000.0), "/s", "demo", mono, wall));
    put(sample("cpu.interrupts_per_s", wave(t, 0.8, 2000.0, 9000.0), "/s", "demo", mono, wall));
    put(sample("cpu.temperature.package", tctl, "°C", "demo", mono, wall));
    put(sample("cpu.load.1", cpu >= 80.0 ? 12.4 : 1.8, "", "demo", mono, wall));
    put(sample("cpu.temperature.ccd.1", wave(t, 0.55, 38.0, 62.0), "°C", "demo", mono, wall));
    {
        auto g = sample("cpu.governor", 1, "", "demo", mono, wall);
        g.unavailable_reason = "powersave";
        put(std::move(g));
        auto e = sample("cpu.epp", 1, "", "demo", mono, wall);
        e.unavailable_reason = "balance_performance";
        put(std::move(e));
    }
    put(sample("cpu.frequency.limit_min", 1750.0, "MHz", "demo", mono, wall));
    put(sample("cpu.frequency.limit_max", 4150.0, "MHz", "demo", mono, wall));
    put(sample("cpu.cache.l3_bytes", 96.0 * 1024 * 1024, "B", "demo", mono, wall));
    put(make_unavailable("cpu.energy.package_watts", "W", "demo",
                         "Acesso restrito",
                         core::MetricStatus::PermissionDenied, mono, wall));
    put(sample("gpu.power.limit", 245.0, "W", "demo", mono, wall));
    put(sample("gtt.used_ratio", wave(t, 2.9, 4.0, 12.0), "%", "demo", mono, wall));
    put(sample("gpu.pcie.width", 16, "lanes", "demo", mono, wall));
    put(sample("gpu.pcie.speed", 32.0, "GT/s", "demo", mono, wall));
    put(sample("memory.sreclaimable_bytes", 1.2e9, "B", "demo", mono, wall));
    put(sample("memory.dirty_bytes", 24e6, "B", "demo", mono, wall));
    put(sample("memory.pressure.full.avg10", 0.1, "%", "demo", mono, wall));
    put(sample("storage.read_iops", wave(t, 3.2, 120.0, 1800.0), "/s", "demo", mono, wall));
    put(sample("network.tcp.retrans_per_s", retrans, "/s", "demo", mono, wall));
    put(sample("network.sockets.tcp_inuse", 28, "", "demo", mono, wall));

    for (int i = 0; i < 8; ++i) {
        core::MetricSample core_util;
        core_util = sample("cpu.core." + std::to_string(i) + ".utilization",
                           wave(t, 0.3 * i, 6.0, 92.0), "%", "demo", mono, wall);
        put(std::move(core_util));
        put(sample("cpu.core." + std::to_string(i) + ".frequency",
                   wave(t, 0.2 * i, 2800.0, 4600.0), "MHz", "demo", mono, wall));
    }

    const double proc_cpu = (phase >= 80 && phase <= 140) ? 41.0 : 18.7;
    snapshot.processes = {
        {.pid = 1842, .name = "compositor", .user = "user", .cpu_percent = 6.2, .memory_bytes = 428e6, .state = "S", .starttime = 1001, .status = core::MetricStatus::Available},
        {.pid = 2104, .name = "shell", .user = "user", .cpu_percent = 3.1, .memory_bytes = 312e6, .state = "S", .starttime = 1002, .status = core::MetricStatus::Available},
        {.pid = 3011, .name = "editor", .user = "user", .cpu_percent = 12.4, .memory_bytes = 890e6, .state = "R", .starttime = 1003, .status = core::MetricStatus::Available},
        {.pid = 4188, .name = "browser", .user = "user", .cpu_percent = proc_cpu, .memory_bytes = 1.6e9, .state = "S", .starttime = 1004, .status = core::MetricStatus::Available},
        {.pid = 5201, .name = "perflens", .user = "user", .cpu_percent = 1.8, .memory_bytes = 96e6, .state = "R", .starttime = 1005, .status = core::MetricStatus::Available},
    };

    snapshot.storage = {
        {.id = "nvme0n1",
         .name = "NVMe 0",
         .kind = "disk",
         .capacity_bytes = 1024.0 * 1024 * 1024 * 1024,
         .used_bytes = 412.0 * 1024 * 1024 * 1024,
         .read_bytes_per_s = read_b,
         .read_iops = 1800,
         .read_latency_ms = disk_q > 1 ? 4.2 : 0.18,
         .busy_ratio = disk_busy,
         .busy_ratio_raw = disk_busy,
         .queue_depth = disk_q,
         .status = core::MetricStatus::Available},
        {.id = "sda",
         .name = "SATA 0",
         .kind = "disk",
         .capacity_bytes = 2048.0 * 1024 * 1024 * 1024,
         .used_bytes = 890.0 * 1024 * 1024 * 1024,
         .busy_ratio = 8.0,
         .busy_ratio_raw = 8.0,
         .queue_depth = 0.2,
         .status = core::MetricStatus::Available},
    };

    snapshot.network = {
        {.id = "wlan0", .name = "wlan0", .operstate = "up", .kind = "wireless", .status = core::MetricStatus::Available},
        {.id = "enp1s0", .name = "enp1s0", .operstate = "down", .kind = "ethernet", .status = core::MetricStatus::Available},
    };

    snapshot.sensors = {
        {.id = "tctl", .label = "Tctl", .unit = "°C", .value = wave(t, 0.5, 38.0, 71.0), .status = core::MetricStatus::Available},
        {.id = "edge", .label = "GPU Edge", .unit = "°C", .value = wave(t, 1.1, 40.0, 76.0), .status = core::MetricStatus::Available},
        {.id = "ppt", .label = "PPT", .unit = "W", .value = wave(t, 1.4, 45.0, 105.0), .status = core::MetricStatus::Available},
        {.id = "fan1", .label = "Ventoinha 1", .unit = "RPM", .value = wave(t, 2.0, 780.0, 1450.0), .status = core::MetricStatus::Available},
    };

    snapshot.stats.total_duration_ms = 0.4;
    snapshot.stats.self_cpu_percent = 0.8;
    snapshot.stats.self_cpu_available = true;
    snapshot.stats.self_rss_bytes = 96.0 * 1024 * 1024;
    snapshot.stats.self_rss_available = true;
    snapshot.stats.collectors = {
        {.id = "cpu", .duration_ms = 0.08, .ran = true},
        {.id = "gpu", .duration_ms = 0.06, .ran = true},
        {.id = "memory", .duration_ms = 0.04, .ran = true},
        {.id = "storage", .duration_ms = 0.05, .ran = true},
        {.id = "network", .duration_ms = 0.03, .ran = true},
        {.id = "sensors", .duration_ms = 0.05, .ran = tick_ % 2 == 1},
        {.id = "processes", .duration_ms = 0.12, .ran = tick_ % 2 == 1},
    };

    return snapshot;
}

} // namespace perflens::collectors
