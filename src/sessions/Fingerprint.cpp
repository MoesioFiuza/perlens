#include "Fingerprint.hpp"

#include "Json.hpp"
#include "core/Version.hpp"
#include "platform/linux/ReadFile.hpp"

#include <sstream>

namespace perflens::sessions {
namespace {

std::string metric_text(const core::TelemetrySnapshot& snap, const char* id) {
    const auto* s = core::find_sample(snap, id);
    if (s == nullptr) {
        return {};
    }
    if (s->ingestible()) {
        std::ostringstream o;
        o << s->value;
        if (!s->unit.empty()) {
            o << ' ' << s->unit;
        }
        return o.str();
    }
    if (!s->unavailable_reason.empty()) {
        return s->unavailable_reason;
    }
    return std::string(core::to_string(s->status));
}

std::string read_trim(const char* path) {
    const auto r = platform::linuxos::read_file(path, 4096);
    if (!r) {
        return {};
    }
    auto s = *r;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) {
        s.pop_back();
    }
    return s;
}

// Governor e EPP são métricas textuais: o valor numérico é um marcador e o
// texto vem no campo de motivo. Sem texto, fica desconhecido.
std::string label_text(const core::TelemetrySnapshot& snap, const char* id) {
    const auto* s = core::find_sample(snap, id);
    if (s == nullptr || !s->ingestible()) {
        return {};
    }
    return s->unavailable_reason;
}

} // namespace

std::string hardware_summary(const core::TelemetrySnapshot& snapshot) {
    std::string cpu;
    std::string gpu;
    for (const auto& d : snapshot.devices) {
        if (cpu.empty() && d.kind == "cpu") {
            cpu = d.name.empty() ? d.id : d.name;
        }
        if (gpu.empty() && d.kind == "gpu") {
            gpu = d.name.empty() ? d.id : d.name;
        }
    }
    std::ostringstream o;
    o << (cpu.empty() ? "CPU n/d" : cpu) << " · " << (gpu.empty() ? "GPU n/d" : gpu);
    return o.str();
}

std::string build_fingerprint(const core::TelemetrySnapshot& snapshot,
                              const platform::linuxos::SystemIdentity& identity,
                              const WorkloadMeta& workload,
                              std::string_view qt_version,
                              bool demonstration) {
    std::vector<std::pair<std::string, std::string>> f;
    f.emplace_back("origin", demonstration ? "demo" : "live");
    f.emplace_back("hostname", identity.hostname);
    f.emplace_back("distribution", identity.distribution);
    f.emplace_back("kernel", identity.kernel);
    f.emplace_back("architecture", identity.architecture);
    f.emplace_back("desktop", identity.desktop);
    f.emplace_back("graphical_session", identity.session);
    f.emplace_back("perflens", core::kAppVersion);
    f.emplace_back("qt", std::string(qt_version));
    f.emplace_back("capture.protocol", "1");
    f.emplace_back("governor", label_text(snapshot, "cpu.governor"));
    f.emplace_back("epp", label_text(snapshot, "cpu.epp"));
    f.emplace_back("freq_min", metric_text(snapshot, "cpu.frequency.limit_min"));
    f.emplace_back("freq_max", metric_text(snapshot, "cpu.frequency.limit_max"));
    f.emplace_back("gpu_power_limit", metric_text(snapshot, "gpu.power.limit"));
    f.emplace_back("pcie_speed", metric_text(snapshot, "gpu.pcie.speed"));
    f.emplace_back("pcie_width", metric_text(snapshot, "gpu.pcie.width"));
    f.emplace_back("platform_profile", read_trim("/sys/firmware/acpi/platform_profile"));
    f.emplace_back("tuned_profile", read_trim("/etc/tuned/active_profile"));
    f.emplace_back("gamemode", platform::linuxos::path_exists("/run/user") &&
                                       platform::linuxos::path_exists("/usr/bin/gamemoded")
                                   ? "detectável"
                                   : "");
    for (const auto& d : snapshot.devices) {
        f.emplace_back("device." + d.kind + "." + d.id, d.vendor + " " + d.name + " " + d.driver);
    }
    if (!workload.application.empty()) {
        f.emplace_back("workload.application", workload.application);
    }
    if (!workload.version.empty()) {
        f.emplace_back("workload.version", workload.version);
    }
    if (!workload.proton.empty()) {
        f.emplace_back("workload.proton", workload.proton);
    }
    if (!workload.resolution.empty()) {
        f.emplace_back("workload.resolution", workload.resolution);
    }
    if (!workload.graphics.empty()) {
        f.emplace_back("workload.graphics", workload.graphics);
    }
    if (!workload.workload_type.empty()) {
        f.emplace_back("workload.type", workload.workload_type);
    }
    if (!workload.notes.empty()) {
        f.emplace_back("workload.notes", workload.notes);
    }
    return json_object(f);
}

} // namespace perflens::sessions
