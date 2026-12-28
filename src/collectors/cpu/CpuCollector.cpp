#include "CpuCollector.hpp"

#include "collectors/SampleFactory.hpp"
#include "platform/linux/Counters.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/Pressure.hpp"
#include "platform/linux/ReadFile.hpp"

#include <algorithm>
#include <map>
#include <sstream>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

namespace {

bool parse_cpu_line(std::string_view line, CpuCollector::CpuTimes& times) {
    // caller already stripped the cpu / cpuN token
    const auto u = linuxos::parse_u64_token(line, 0);
    const auto n = linuxos::parse_u64_token(line, 1);
    const auto s = linuxos::parse_u64_token(line, 2);
    const auto i = linuxos::parse_u64_token(line, 3);
    if (!u || !n || !s || !i) {
        return false;
    }
    times.user = *u;
    times.nice = *n;
    times.system = *s;
    times.idle = *i;
    times.iowait = linuxos::parse_u64_token(line, 4).value_or(0);
    times.irq = linuxos::parse_u64_token(line, 5).value_or(0);
    times.softirq = linuxos::parse_u64_token(line, 6).value_or(0);
    times.steal = linuxos::parse_u64_token(line, 7).value_or(0);
    return true;
}

std::optional<double> read_freq_mhz(int cpu) {
    const auto path_scale = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/cpufreq/scaling_cur_freq";
    const auto path_info = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/cpufreq/cpuinfo_cur_freq";
    const auto path_avg = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/cpufreq/cpuinfo_avg_freq";
    for (const auto* path : {path_scale.c_str(), path_info.c_str(), path_avg.c_str()}) {
        const auto text = linuxos::read_file(path, 64);
        if (!text) {
            continue;
        }
        const auto khz = linuxos::parse_u64(*text);
        if (khz) {
            return static_cast<double>(*khz) / 1000.0;
        }
    }
    return std::nullopt;
}

int read_int_file(const std::string& path, int fallback) {
    const auto text = linuxos::read_file(path, 32);
    if (!text) {
        return fallback;
    }
    return static_cast<int>(linuxos::parse_i64(*text).value_or(fallback));
}

} // namespace

void CpuCollector::discover() {
    topology_.clear();
    model_.clear();
    if (const auto cpuinfo = linuxos::read_file("/proc/cpuinfo", 512 * 1024)) {
        std::istringstream stream(*cpuinfo);
        std::string line;
        while (std::getline(stream, line)) {
            if (line.rfind("model name", 0) == 0) {
                const auto colon = line.find(':');
                if (colon != std::string::npos) {
                    model_ = std::string(linuxos::trim(std::string_view(line).substr(colon + 1)));
                }
                break;
            }
        }
    }

    const auto names = linuxos::list_directory("/sys/devices/system/cpu");
    std::vector<int> indices;
    for (const auto& name : names) {
        if (name.rfind("cpu", 0) != 0) {
            continue;
        }
        const auto idx = linuxos::parse_i64(name.substr(3));
        if (!idx) {
            continue;
        }
        indices.push_back(static_cast<int>(*idx));
    }
    std::sort(indices.begin(), indices.end());

    for (int index : indices) {
        LogicalCpu cpu;
        cpu.index = index;
        const auto base = "/sys/devices/system/cpu/cpu" + std::to_string(index) + "/topology/";
        cpu.package = read_int_file(base + "physical_package_id", 0);
        cpu.die = read_int_file(base + "die_id", 0);
        cpu.core = read_int_file(base + "core_id", index);
        topology_.push_back(cpu);
    }
    discovered_ = true;
}

void CpuCollector::emit_cached_policy(core::TelemetrySnapshot& snapshot) {
    for (auto sample : last_policy_) {
        sample.freshness = core::ObservationFreshness::Reused;
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    }
}

void CpuCollector::collect_policy(core::TelemetrySnapshot& snapshot) {
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    last_policy_.clear();
    const auto put = [&](core::MetricSample sample) {
        last_policy_.push_back(sample);
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    };

    const auto cpu0 = std::string("/sys/devices/system/cpu/cpu0/cpufreq/");
    auto text_or_fail = [&](const std::string& path) {
        const auto text = linuxos::read_file(path, 128);
        if (!text) {
            ++read_failures_;
        }
        return text;
    };

    if (const auto gov = text_or_fail(cpu0 + "scaling_governor")) {
        auto s = make_sample("cpu.governor", 1, "", "collector.cpu", mono, wall);
        s.unavailable_reason = std::string(linuxos::trim(*gov));
        put(std::move(s));
    } else {
        put(make_unavailable("cpu.governor", "", "collector.cpu", "cpufreq governor não exposto",
                             core::MetricStatus::Unavailable, mono, wall));
    }

    if (const auto epp = linuxos::read_file(cpu0 + "energy_performance_preference", 128)) {
        auto s = make_sample("cpu.epp", 1, "", "collector.cpu", mono, wall);
        s.unavailable_reason = std::string(linuxos::trim(*epp));
        put(std::move(s));
    } else {
        put(make_unavailable("cpu.epp", "", "collector.cpu", "EPP não exposto por este cpufreq",
                             core::MetricStatus::Unsupported, mono, wall));
    }

    auto freq_file = [&](const char* rel, const char* id, const char* missing) {
        if (const auto text = linuxos::read_file(cpu0 + rel, 64)) {
            if (const auto khz = linuxos::parse_u64(*text)) {
                put(make_sample(id, static_cast<double>(*khz) / 1000.0, "MHz", "collector.cpu", mono, wall));
                return;
            }
        }
        put(make_unavailable(id, "MHz", "collector.cpu", missing, core::MetricStatus::Unavailable, mono, wall));
    };
    freq_file("scaling_min_freq", "cpu.frequency.limit_min", "scaling_min_freq ausente");
    freq_file("scaling_max_freq", "cpu.frequency.limit_max", "scaling_max_freq ausente");
    freq_file("cpuinfo_min_freq", "cpu.frequency.hardware_min", "cpuinfo_min_freq ausente");
    freq_file("cpuinfo_max_freq", "cpu.frequency.hardware_max", "cpuinfo_max_freq ausente");

    // Inventário de cache a partir de cpu0 (tamanho reportado pelo kernel, sem multiplicar).
    struct Cache {
        int level{0};
        std::string type;
        double bytes{0};
    };
    std::vector<Cache> caches;
    const auto cache_root = "/sys/devices/system/cpu/cpu0/cache";
    for (const auto& name : linuxos::list_directory(cache_root)) {
        if (name.rfind("index", 0) != 0) {
            continue;
        }
        const auto base = std::string(cache_root) + "/" + name + "/";
        Cache c;
        if (const auto lvl = linuxos::read_file(base + "level", 16)) {
            c.level = static_cast<int>(linuxos::parse_i64(*lvl).value_or(0));
        }
        if (const auto type = linuxos::read_file(base + "type", 32)) {
            c.type = std::string(linuxos::trim(*type));
        }
        if (const auto size = linuxos::read_file(base + "size", 32)) {
            auto view = linuxos::trim(*size);
            double scale = 1.0;
            if (!view.empty() && (view.back() == 'K' || view.back() == 'k')) {
                scale = 1024.0;
                view = view.substr(0, view.size() - 1);
            } else if (!view.empty() && (view.back() == 'M' || view.back() == 'm')) {
                scale = 1024.0 * 1024.0;
                view = view.substr(0, view.size() - 1);
            }
            if (const auto n = linuxos::parse_f64(view)) {
                c.bytes = *n * scale;
            }
        }
        if (c.level > 0 && c.bytes > 0) {
            caches.push_back(c);
        }
    }
    auto emit_cache = [&](int level, const char* type, const char* id) {
        for (const auto& c : caches) {
            if (c.level == level && (type == nullptr || c.type == type)) {
                put(make_sample(id, c.bytes, "B", "collector.cpu", mono, wall));
                return;
            }
        }
        put(make_unavailable(id, "B", "collector.cpu", "Cache não enumerada em sysfs",
                             core::MetricStatus::Unavailable, mono, wall));
    };
    emit_cache(1, "Data", "cpu.cache.l1d_bytes");
    emit_cache(1, "Instruction", "cpu.cache.l1i_bytes");
    emit_cache(2, nullptr, "cpu.cache.l2_bytes");
    emit_cache(3, nullptr, "cpu.cache.l3_bytes");

    bool saw_tctl = false;
    for (const auto& hw : linuxos::list_directory("/sys/class/hwmon")) {
        const auto base = std::string("/sys/class/hwmon/") + hw + "/";
        const auto name = linuxos::read_file(base + "name", 64);
        if (!name || linuxos::trim(*name) != "k10temp") {
            continue;
        }
        for (const auto& file : linuxos::list_directory(base.c_str())) {
            if (file.rfind("temp", 0) != 0 || file.find("_label") == std::string::npos) {
                continue;
            }
            const auto label = linuxos::read_file(base + file, 64);
            const auto input_name = file.substr(0, file.find("_label")) + "_input";
            const auto input = linuxos::read_file(base + input_name, 32);
            if (!label || !input) {
                continue;
            }
            const auto millideg = linuxos::parse_f64(*input);
            if (!millideg) {
                continue;
            }
            const auto tag = std::string(linuxos::trim(*label));
            const double celsius = *millideg / 1000.0;
            if (tag == "Tctl" || tag == "Tdie") {
                put(make_sample("cpu.temperature.package", celsius, "°C", "collector.cpu", mono, wall));
                saw_tctl = true;
            } else if (tag.rfind("Tccd", 0) == 0) {
                std::string id = "cpu.temperature.ccd";
                if (tag.size() > 4) {
                    id += ".";
                    id += tag.substr(4);
                }
                put(make_sample(id, celsius, "°C", "collector.cpu", mono, wall));
            }
        }
    }
    if (!saw_tctl) {
        put(make_unavailable("cpu.temperature.package", "°C", "collector.cpu",
                             "k10temp/coretemp não enumerado", core::MetricStatus::Unavailable, mono, wall));
    }
}

void CpuCollector::collect_energy(core::TelemetrySnapshot& snapshot) {
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    const auto put = [&](core::MetricSample sample) { snapshot.samples.insert_or_assign(sample.id, std::move(sample)); };

    std::string energy_path;
    for (const auto& name : linuxos::list_directory("/sys/class/powercap")) {
        if (name.rfind("intel-rapl:", 0) != 0 && name.rfind("amd-rapl:", 0) != 0) {
            continue;
        }
        if (name.find(':', name.find(':') + 1) != std::string::npos) {
            continue; // subdomínio core/uncore
        }
        const auto path = std::string("/sys/class/powercap/") + name + "/energy_uj";
        if (linuxos::path_exists(path.c_str())) {
            energy_path = path;
            break;
        }
    }
    if (energy_path.empty()) {
        put(make_unavailable("cpu.energy.package_watts", "W", "collector.cpu",
                             "powercap RAPL não enumerado", core::MetricStatus::Unsupported, mono, wall));
        return;
    }
    const auto text = linuxos::read_file(energy_path, 64);
    if (!text) {
        ++read_failures_;
        put(make_unavailable("cpu.energy.package_watts", "W", "collector.cpu",
                             "Acesso restrito",
                             linuxos::to_status(text.error()), mono, wall));
        return;
    }
    const auto uj = linuxos::parse_u64(*text);
    if (!uj) {
        put(make_unavailable("cpu.energy.package_watts", "W", "collector.cpu", "energy_uj inválido",
                             core::MetricStatus::Error, mono, wall));
        return;
    }
    const double joules = static_cast<double>(*uj) / 1'000'000.0;
    if (rapl_valid_ && mono > rapl_ts_ && joules >= rapl_joules_) {
        const double dt = std::chrono::duration<double>(mono - rapl_ts_).count();
        if (dt > 0.0) {
            put(make_sample("cpu.energy.package_watts", (joules - rapl_joules_) / dt, "W", "collector.cpu",
                            mono, wall));
        } else {
            put(make_unavailable("cpu.energy.package_watts", "W", "collector.cpu",
                                 "Intervalo RAPL nulo", core::MetricStatus::Stale, mono, wall));
        }
    } else {
        put(make_unavailable("cpu.energy.package_watts", "W", "collector.cpu",
                             "Aguardando amostra de referência RAPL", core::MetricStatus::Unavailable, mono,
                             wall));
    }
    rapl_joules_ = joules;
    rapl_ts_ = mono;
    rapl_valid_ = true;
}

void CpuCollector::parse_stat(std::vector<LogicalCpu>& logical,
                              CpuTimes& aggregate,
                              bool& aggregate_valid,
                              std::uint64_t& ctxt,
                              std::uint64_t& intr) {
    logical = topology_;
    aggregate_valid = false;
    ctxt = 0;
    intr = 0;
    const auto text = linuxos::read_file("/proc/stat", 256 * 1024);
    if (!text) {
        ++read_failures_;
        return;
    }
    std::istringstream stream(*text);
    std::string line;
    std::unordered_map<int, CpuTimes> by_index;
    while (std::getline(stream, line)) {
        if (line.rfind("ctxt ", 0) == 0) {
            ctxt = linuxos::parse_u64(line.substr(5)).value_or(0);
            continue;
        }
        if (line.rfind("intr ", 0) == 0) {
            intr = linuxos::parse_u64(line.substr(5)).value_or(0);
            continue;
        }
        if (line.rfind("cpu", 0) != 0) {
            continue;
        }
        if (line.size() > 3 && (line[3] == ' ' || line[3] == '\t')) {
            CpuTimes times;
            if (parse_cpu_line(std::string_view(line).substr(3), times)) {
                aggregate = times;
                aggregate_valid = true;
            }
            continue;
        }
        std::size_t start = 3;
        while (start < line.size() && line[start] >= '0' && line[start] <= '9') {
            ++start;
        }
        const auto idx = linuxos::parse_i64(std::string_view(line).substr(3, start - 3));
        if (!idx) {
            continue;
        }
        CpuTimes times;
        if (parse_cpu_line(std::string_view(line).substr(start), times)) {
            by_index[static_cast<int>(*idx)] = times;
        }
    }
    for (auto& cpu : logical) {
        const auto it = by_index.find(cpu.index);
        if (it != by_index.end()) {
            cpu.times = it->second;
            cpu.times_valid = true;
        }
    }
}

void CpuCollector::emit_times(core::TelemetrySnapshot& snapshot,
                              const std::string& prefix,
                              const CpuTimes& previous,
                              const CpuTimes& current,
                              bool previous_valid) {
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    const auto put = [&](core::MetricSample sample) { snapshot.samples.insert_or_assign(sample.id, std::move(sample)); };

    if (!previous_valid) {
        put(make_unavailable(prefix + "utilization", "%", "collector.cpu",
                             "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono, wall));
        put(make_unavailable(prefix + "iowait", "%", "collector.cpu",
                             "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono, wall));
        return;
    }

    const auto d_total = linuxos::delta(previous.total(), current.total());
    if (!d_total || *d_total <= 0.0) {
        put(make_unavailable(prefix + "utilization", "%", "collector.cpu",
                             "Intervalo nulo ou reinício de contador", core::MetricStatus::Stale, mono, wall));
        return;
    }

    const double total = *d_total;
    const auto pct = [&](std::uint64_t prev, std::uint64_t now) {
        const auto d = linuxos::delta(prev, now).value_or(0.0);
        return 100.0 * d / total;
    };

    // Utilização de computação: exclui idle e iowait. iowait é reportado à parte.
    // guest/guest_nice não entram: já estão incluídos em user/nice.
    const double busy = 100.0 - pct(previous.idle, current.idle) - pct(previous.iowait, current.iowait);
    put(make_sample(prefix + "utilization", std::clamp(busy, 0.0, 100.0), "%", "collector.cpu", mono, wall));
    put(make_sample(prefix + "iowait", pct(previous.iowait, current.iowait), "%", "collector.cpu", mono, wall));
    put(make_sample(prefix + "time.user", pct(previous.user, current.user), "%", "collector.cpu", mono, wall));
    put(make_sample(prefix + "time.nice", pct(previous.nice, current.nice), "%", "collector.cpu", mono, wall));
    put(make_sample(prefix + "time.system", pct(previous.system, current.system), "%", "collector.cpu",
                    mono, wall));
    put(make_sample(prefix + "time.idle", pct(previous.idle, current.idle), "%", "collector.cpu", mono, wall));
    put(make_sample(prefix + "time.iowait", pct(previous.iowait, current.iowait), "%", "collector.cpu",
                    mono, wall));
    put(make_sample(prefix + "time.irq", pct(previous.irq, current.irq), "%", "collector.cpu", mono, wall));
    put(make_sample(prefix + "time.softirq", pct(previous.softirq, current.softirq), "%", "collector.cpu",
                    mono, wall));
    put(make_sample(prefix + "time.steal", pct(previous.steal, current.steal), "%", "collector.cpu", mono, wall));
}

void CpuCollector::collect(core::TelemetrySnapshot& snapshot) {
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    const auto put = [&](core::MetricSample sample) { snapshot.samples.insert_or_assign(sample.id, std::move(sample)); };
    read_failures_ = 0;

    if (!discovered_ || topology_.empty()) {
        discover();
    }

    std::vector<LogicalCpu> logical;
    CpuTimes aggregate{};
    bool aggregate_valid = false;
    std::uint64_t ctxt = 0;
    std::uint64_t intr = 0;
    parse_stat(logical, aggregate, aggregate_valid, ctxt, intr);

    if (aggregate_valid) {
        emit_times(snapshot, "cpu.", previous_total_, aggregate, previous_total_valid_);
        previous_total_ = aggregate;
        previous_total_valid_ = true;
    } else {
        put(make_unavailable("cpu.utilization", "%", "collector.cpu", "Falha a ler /proc/stat",
                             core::MetricStatus::Error, mono, wall));
    }

    double freq_sum = 0;
    int freq_count = 0;
    for (const auto& cpu : logical) {
        const auto prefix = "cpu.logical." + std::to_string(cpu.index) + ".";
        if (cpu.times_valid) {
            const auto prev_it = previous_logical_.find(cpu.index);
            emit_times(snapshot, prefix, prev_it == previous_logical_.end() ? CpuTimes{} : prev_it->second,
                       cpu.times, prev_it != previous_logical_.end());
            previous_logical_[cpu.index] = cpu.times;
            // compatibilidade com a UI do ciclo 1
            if (const auto* util = core::find_sample(snapshot, prefix + "utilization")) {
                auto copy = *util;
                copy.id = "cpu.core." + std::to_string(cpu.index) + ".utilization";
                snapshot.samples.insert_or_assign(copy.id, copy);
            }
        }
        if (const auto mhz = read_freq_mhz(cpu.index)) {
            put(make_sample(prefix + "frequency", *mhz, "MHz", "collector.cpu", mono, wall));
            put(make_sample("cpu.core." + std::to_string(cpu.index) + ".frequency", *mhz, "MHz",
                            "collector.cpu", mono, wall));
            freq_sum += *mhz;
            ++freq_count;
            if (observed_min_mhz_ < 0.0 || *mhz < observed_min_mhz_) {
                observed_min_mhz_ = *mhz;
            }
            if (*mhz > observed_max_mhz_) {
                observed_max_mhz_ = *mhz;
            }
        } else {
            put(make_unavailable(prefix + "frequency", "MHz", "collector.cpu",
                                 "Frequência não exposta pelo cpufreq", core::MetricStatus::Unavailable, mono,
                                 wall));
        }
    }
    if (freq_count > 0) {
        put(make_sample("cpu.frequency", freq_sum / static_cast<double>(freq_count), "MHz", "collector.cpu",
                        mono, wall));
    } else {
        put(make_unavailable("cpu.frequency", "MHz", "collector.cpu", "Nenhuma frequência disponível",
                             core::MetricStatus::Unavailable, mono, wall));
    }

    if (const auto load = linuxos::read_file("/proc/loadavg", 128)) {
        const auto l1 = linuxos::parse_f64(linuxos::trim(*load).substr(0, load->find(' ')));
        std::istringstream ls(*load);
        double a = 0, b = 0, c = 0;
        ls >> a >> b >> c;
        put(make_sample("cpu.load.1", a, "", "collector.cpu", mono, wall));
        put(make_sample("cpu.load.5", b, "", "collector.cpu", mono, wall));
        put(make_sample("cpu.load.15", c, "", "collector.cpu", mono, wall));
        (void)l1;
    }

    if (ctxt_.valid || ctxt > 0) {
        linuxos::CounterSample now{ctxt, mono, true};
        if (const auto rate = linuxos::rate_per_second(ctxt_, now)) {
            put(make_sample("cpu.context_switches_per_s", *rate, "/s", "collector.cpu", mono, wall));
        } else {
            put(make_unavailable("cpu.context_switches_per_s", "/s", "collector.cpu",
                                 "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono,
                                 wall));
        }
        ctxt_ = now;
    }
    if (intr_.valid || intr > 0) {
        linuxos::CounterSample now{intr, mono, true};
        if (const auto rate = linuxos::rate_per_second(intr_, now)) {
            put(make_sample("cpu.interrupts_per_s", *rate, "/s", "collector.cpu", mono, wall));
        } else {
            put(make_unavailable("cpu.interrupts_per_s", "/s", "collector.cpu",
                                 "Aguardando amostra de referência", core::MetricStatus::Unavailable, mono,
                                 wall));
        }
        intr_ = now;
    }

    if (observed_min_mhz_ >= 0.0) {
        put(make_sample("cpu.frequency.observed_min", observed_min_mhz_, "MHz", "collector.cpu", mono, wall));
        put(make_sample("cpu.frequency.observed_max", observed_max_mhz_, "MHz", "collector.cpu", mono, wall));
    }

    if (const auto pressure = linuxos::read_file("/proc/pressure/cpu", 4096)) {
        const auto psi = linuxos::parse_pressure(*pressure);
        if (psi.some) {
            put(make_sample("cpu.pressure.some.avg10", psi.some_avg10, "%", "collector.cpu", mono, wall));
        }
        if (psi.full) {
            put(make_sample("cpu.pressure.full.avg10", psi.full_avg10, "%", "collector.cpu", mono, wall));
        }
    } else {
        ++read_failures_;
        put(make_unavailable("cpu.pressure.some.avg10", "%", "collector.cpu",
                             pressure.error() == linuxos::ReadError::Permission
                                 ? "Sem permissão para /proc/pressure/cpu"
                                 : "PSI de CPU não disponível",
                             linuxos::to_status(pressure.error()), mono, wall));
    }

    bool saw_tctl = false;
    for (const auto& hw : linuxos::list_directory("/sys/class/hwmon")) {
        const auto base = std::string("/sys/class/hwmon/") + hw + "/";
        const auto name = linuxos::read_file(base + "name", 64);
        if (!name || linuxos::trim(*name) != "k10temp") {
            continue;
        }
        for (const auto& file : linuxos::list_directory(base.c_str())) {
            if (file.rfind("temp", 0) != 0 || file.find("_label") == std::string::npos) {
                continue;
            }
            const auto label = linuxos::read_file(base + file, 64);
            const auto input = linuxos::read_file(base + file.substr(0, file.find("_label")) + "_input", 32);
            if (!label || !input) {
                continue;
            }
            const auto millideg = linuxos::parse_f64(*input);
            if (!millideg) {
                continue;
            }
            const auto tag = std::string(linuxos::trim(*label));
            const double celsius = *millideg / 1000.0;
            if (tag == "Tctl" || tag == "Tdie") {
                put(make_sample("cpu.temperature.package", celsius, "°C", "collector.cpu", mono, wall));
                saw_tctl = true;
            } else if (tag.rfind("Tccd", 0) == 0) {
                put(make_sample("cpu.temperature.ccd." + tag.substr(4), celsius, "°C", "collector.cpu",
                                mono, wall));
            }
        }
    }
    if (!saw_tctl && snapshot.samples.find("cpu.temperature.package") == snapshot.samples.end()) {
        put(make_unavailable("cpu.temperature.package", "°C", "collector.cpu",
                             "k10temp/coretemp não enumerado", core::MetricStatus::Unavailable, mono, wall));
    }

    core::HardwareDevice device;
    device.id = "cpu-package";
    device.kind = "cpu";
    device.name = model_.empty() ? "Processador" : model_;
    device.vendor = model_.find("AMD") != std::string::npos ? "AMD" : "";
    device.driver = "";
    device.notes = std::to_string(logical.size()) + " CPUs lógicas";
    snapshot.devices.push_back(std::move(device));

    std::unordered_map<int, core::TopologyNode*> packages;
    snapshot.topology.root.id = "machine";
    snapshot.topology.root.kind = core::TopologyKind::Machine;
    snapshot.topology.root.label = "Máquina";
    snapshot.topology.root.children.clear();

    std::map<int, std::map<int, std::vector<LogicalCpu>>> grouped;
    for (const auto& cpu : logical) {
        grouped[cpu.package][cpu.core].push_back(cpu);
    }
    for (auto& [pkg, cores] : grouped) {
        core::TopologyNode package;
        package.id = "package-" + std::to_string(pkg);
        package.kind = core::TopologyKind::Package;
        package.label = "Pacote " + std::to_string(pkg);
        package.logical_index = pkg;
        for (auto& [core_id, threads] : cores) {
            core::TopologyNode core;
            core.id = "core-" + std::to_string(pkg) + "-" + std::to_string(core_id);
            core.kind = core::TopologyKind::Core;
            core.label = "Núcleo " + std::to_string(core_id);
            core.logical_index = core_id;
            for (const auto& thread : threads) {
                core::TopologyNode t;
                t.id = "thread-" + std::to_string(thread.index);
                t.kind = core::TopologyKind::Thread;
                t.label = "CPU " + std::to_string(thread.index);
                t.logical_index = thread.index;
                core.children.push_back(std::move(t));
            }
            package.children.push_back(std::move(core));
        }
        snapshot.topology.root.children.push_back(std::move(package));
    }

    put(make_sample("cpu.logical.count", static_cast<double>(logical.size()), "", "collector.cpu", mono, wall));
    put(make_sample("cpu.core.count", static_cast<double>([&] {
                        std::size_t n = 0;
                        for (const auto& pkg : grouped) {
                            n += pkg.second.size();
                        }
                        return n;
                    }()),
                    "", "collector.cpu", mono, wall));
}

} // namespace perflens::collectors
