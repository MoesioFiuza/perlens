#include "GpuCollector.hpp"

#include "collectors/CollectorCache.hpp"
#include "collectors/SampleFactory.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/PciIds.hpp"
#include "platform/linux/ReadFile.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

namespace {

std::optional<double> read_number(const std::string& path) {
    const auto text = linuxos::read_file(path, 128);
    if (!text) {
        return std::nullopt;
    }
    return linuxos::parse_f64(*text);
}

std::string read_trimmed(const std::string& path) {
    const auto text = linuxos::read_file(path, 256);
    if (!text) {
        return {};
    }
    return std::string(linuxos::trim(*text));
}

} // namespace

void GpuCollector::discover() {
    devices_.clear();
    hardware_.clear();
    for (const auto& name : linuxos::list_directory("/sys/class/drm")) {
        if (name.rfind("card", 0) != 0) {
            continue;
        }
        if (name.find('-') != std::string::npos) {
            continue; // conector, não o cartão
        }
        Device device;
        device.card = name;
        const auto base = "/sys/class/drm/" + name + "/device/";
        device.vendor = read_trimmed(base + "vendor");
        device.device_id = read_trimmed(base + "device");
        if (const auto driver = linuxos::read_file(base + "uevent", 4096)) {
            const auto pos = driver->find("DRIVER=");
            if (pos != std::string::npos) {
                auto line = driver->substr(pos + 7);
                line = line.substr(0, line.find('\n'));
                device.driver = std::string(linuxos::trim(line));
            }
            const auto slot = driver->find("PCI_SLOT_NAME=");
            if (slot != std::string::npos) {
                auto line = driver->substr(slot + 14);
                line = line.substr(0, line.find('\n'));
                device.pci = std::string(linuxos::trim(line));
            }
        }
        const auto hwmon_root = base + "hwmon";
        for (const auto& hw : linuxos::list_directory(hwmon_root.c_str())) {
            if (hw.rfind("hwmon", 0) == 0) {
                device.hwmon = hwmon_root + "/" + hw;
                break;
            }
        }
        if (!device.hwmon.empty()) {
            for (const auto& file : linuxos::list_directory(device.hwmon.c_str())) {
                if (!file.starts_with("temp") || !file.ends_with("_input")) {
                    continue;
                }
                const auto prefix = file.substr(0, file.find("_input"));
                const auto label = read_trimmed(device.hwmon + "/" + prefix + "_label");
                const auto path = device.hwmon + "/" + file;
                if (label == "edge" || (label.empty() && prefix == "temp1")) {
                    device.temperatures.emplace_back(path, "gpu.temperature");
                }
                if (label == "junction" || label == "hotspot") {
                    device.temperatures.emplace_back(path, "gpu.temperature.junction");
                } else if (label == "mem" || label == "memory") {
                    device.temperatures.emplace_back(path, "gpu.temperature.memory");
                }
            }
        }
        core::HardwareDevice hw;
        hw.id = device.pci.empty() ? device.card : device.pci;
        hw.kind = "gpu";
        hw.name = linuxos::lookup_pci_device(device.vendor, device.device_id);
        if (hw.name.empty()) {
            hw.name = device.vendor == "0x1002" ? "AMD GPU " + device.device_id
                                               : device.card + " " + device.vendor + ":" + device.device_id;
        }
        hw.vendor = device.vendor == "0x1002" ? "AMD" : device.vendor;
        hw.driver = device.driver;
        hw.notes = device.pci.empty() ? device.card : device.pci + " · " + device.card;
        hardware_.push_back(std::move(hw));
        devices_.push_back(std::move(device));
    }
    const auto amd = std::ranges::find(devices_, "amdgpu", &Device::driver);
    if (amd != devices_.end()) {
        std::iter_swap(devices_.begin(), amd);
    }
}

void GpuCollector::replay_util(core::TelemetrySnapshot& snapshot) {
    snapshot.devices.insert(snapshot.devices.end(), hardware_.begin(), hardware_.end());
    replay_samples(snapshot, last_util_);
}

void GpuCollector::replay_memory(core::TelemetrySnapshot& snapshot) {
    replay_samples(snapshot, last_memory_);
}

void GpuCollector::replay_thermal(core::TelemetrySnapshot& snapshot) {
    replay_samples(snapshot, last_thermal_);
}

void GpuCollector::collect(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    last_util_.clear();
    const auto put = [&](core::MetricSample sample) {
        last_util_.push_back(sample);
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    };

    if (inventory_due(inventory_ts_, mono)) {
        discover();
    }

    if (devices_.empty()) {
        put(make_unavailable("gpu.utilization", "%", "collector.gpu", "Nenhum dispositivo DRM encontrado",
                             core::MetricStatus::Unavailable, mono, wall));
        return;
    }

    snapshot.devices.insert(snapshot.devices.end(), hardware_.begin(), hardware_.end());
    const auto& gpu = devices_.front();
    const auto base = "/sys/class/drm/" + gpu.card + "/device/";
    const bool amd = gpu.driver == "amdgpu";
    if (const auto value = read_number(base + "gpu_busy_percent")) {
        put(make_sample("gpu.utilization", *value, "%", "collector.gpu", mono, wall));
    } else {
        if (amd) {
            ++read_failures_;
        }
        put(make_unavailable("gpu.utilization", "%", "collector.gpu",
                             amd ? "gpu_busy_percent indisponível" : "Interface não documentada para este driver",
                             amd ? core::MetricStatus::Unavailable : core::MetricStatus::Unsupported, mono, wall));
    }
    {
        auto ids = make_sample("gpu.pci.id", 1, "", "collector.gpu", mono, wall);
        ids.unavailable_reason = gpu.vendor + ":" + gpu.device_id;
        put(std::move(ids));
    }
}

void GpuCollector::collect_memory(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    last_memory_.clear();
    const auto put = [&](core::MetricSample sample) {
        last_memory_.push_back(sample);
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    };
    if (inventory_ts_ == std::chrono::steady_clock::time_point{}) {
        inventory_ts_ = mono;
        discover();
    }
    if (devices_.empty()) {
        put(make_unavailable("vram.used_ratio", "%", "collector.gpu", "Nenhum dispositivo DRM encontrado",
                             core::MetricStatus::Unavailable, mono, wall));
        return;
    }
    const auto& gpu = devices_.front();
    const auto base = "/sys/class/drm/" + gpu.card + "/device/";
    const bool amd = gpu.driver == "amdgpu";
    const auto vram_total = read_number(base + "mem_info_vram_total");
    const auto vram_used = read_number(base + "mem_info_vram_used");
    if (amd) {
        read_failures_ += !vram_total + !vram_used;
    }
    if (vram_total && vram_used && *vram_total > 0.0) {
        put(make_sample("vram.total_bytes", *vram_total, "B", "collector.gpu", mono, wall));
        put(make_sample("vram.used_bytes", *vram_used, "B", "collector.gpu", mono, wall));
        put(make_sample("vram.used_ratio", 100.0 * *vram_used / *vram_total, "%", "collector.gpu", mono, wall));
    } else {
        put(make_unavailable("vram.used_ratio", "%", "collector.gpu", "VRAM não exposta em sysfs",
                             core::MetricStatus::Unavailable, mono, wall));
        put(make_unavailable("vram.used_bytes", "B", "collector.gpu", "VRAM não exposta em sysfs",
                             core::MetricStatus::Unavailable, mono, wall));
    }
    const auto gtt_total = read_number(base + "mem_info_gtt_total");
    const auto gtt_used = read_number(base + "mem_info_gtt_used");
    if (amd) {
        read_failures_ += !gtt_total + !gtt_used;
    }
    if (gtt_total && gtt_used && *gtt_total > 0.0) {
        put(make_sample("gtt.total_bytes", *gtt_total, "B", "collector.gpu", mono, wall));
        put(make_sample("gtt.used_bytes", *gtt_used, "B", "collector.gpu", mono, wall));
        put(make_sample("gtt.used_ratio", 100.0 * *gtt_used / *gtt_total, "%", "collector.gpu", mono, wall));
    } else {
        put(make_unavailable("gtt.used_ratio", "%", "collector.gpu", "GTT não exposto em sysfs",
                             amd ? core::MetricStatus::Unavailable : core::MetricStatus::Unsupported, mono, wall));
    }
}

void GpuCollector::collect_thermal(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    last_thermal_.clear();
    const auto put = [&](core::MetricSample sample) {
        last_thermal_.push_back(sample);
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    };
    if (inventory_ts_ == std::chrono::steady_clock::time_point{}) {
        inventory_ts_ = mono;
        discover();
    }
    if (devices_.empty()) {
        put(make_unavailable("gpu.temperature", "°C", "collector.gpu", "Nenhum dispositivo DRM encontrado",
                             core::MetricStatus::Unavailable, mono, wall));
        return;
    }
    const auto& gpu = devices_.front();
    if (!gpu.hwmon.empty()) {
        for (const auto& [path, id] : gpu.temperatures) {
            if (const auto input = read_number(path)) {
                put(make_sample(id, *input * 0.001, "°C", "collector.gpu", mono, wall));
            } else {
                ++read_failures_;
                put(make_unavailable(id, "°C", "collector.gpu", "Leitura de temperatura indisponível",
                                     core::MetricStatus::Unavailable, mono, wall));
            }
        }
        if (const auto p = read_number(gpu.hwmon + "/power1_average")) {
            put(make_sample("gpu.power", *p / 1'000'000.0, "W", "collector.gpu", mono, wall));
        } else {
            put(make_unavailable("gpu.power", "W", "collector.gpu", "Potência média não exposta",
                                 core::MetricStatus::Unavailable, mono, wall));
        }
        if (const auto cap = read_number(gpu.hwmon + "/power1_cap")) {
            put(make_sample("gpu.power.limit", *cap / 1'000'000.0, "W", "collector.gpu", mono, wall));
        }
        if (const auto fan = read_number(gpu.hwmon + "/fan1_input")) {
            put(make_sample("gpu.fan_rpm", *fan, "RPM", "collector.gpu", mono, wall));
        }
        if (const auto sclk = read_number(gpu.hwmon + "/freq1_input")) {
            put(make_sample("gpu.frequency", *sclk / 1'000'000.0, "MHz", "collector.gpu", mono, wall));
        }
        if (const auto mclk = read_number(gpu.hwmon + "/freq2_input")) {
            put(make_sample("gpu.memory_frequency", *mclk / 1'000'000.0, "MHz", "collector.gpu", mono, wall));
        }
    } else {
        put(make_unavailable("gpu.temperature", "°C", "collector.gpu", "hwmon da GPU não encontrado",
                             core::MetricStatus::Unavailable, mono, wall));
        put(make_unavailable("gpu.power", "W", "collector.gpu", "hwmon da GPU não encontrado",
                             core::MetricStatus::Unavailable, mono, wall));
    }
}

void GpuCollector::replay_link(core::TelemetrySnapshot& snapshot) {
    replay_samples(snapshot, last_link_);
}

void GpuCollector::collect_link(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    last_link_.clear();
    const auto put = [&](core::MetricSample sample) {
        last_link_.push_back(sample);
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    };
    if (devices_.empty()) {
        put(make_unavailable("gpu.pcie.speed", "GT/s", "collector.gpu", "Sem dispositivo DRM",
                             core::MetricStatus::Unavailable, mono, wall));
        return;
    }
    emit_link(snapshot, devices_.front());
}

void GpuCollector::emit_link(core::TelemetrySnapshot& snapshot, const Device& gpu) {
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    const auto put = [&](core::MetricSample sample) {
        last_link_.push_back(sample);
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    };
    const auto base = "/sys/class/drm/" + gpu.card + "/device/";
    auto speed = [&](const char* file, const char* id) {
        const auto text = linuxos::read_file(base + file, 64);
        if (!text) {
            ++read_failures_;
            put(make_unavailable(id, "GT/s", "collector.gpu", "Link PCIe não exposto",
                                 core::MetricStatus::Unavailable, mono, wall));
            return;
        }
        const auto link = linuxos::trim(*text);
        double value{};
        const auto parsed = std::from_chars(link.data(), link.data() + link.size(), value);
        const auto suffix = linuxos::trim(link.substr(parsed.ptr - link.data()));
        if (parsed.ec != std::errc{} || !std::isfinite(value) || value <= 0
            || (suffix != "GT/s" && suffix != "GT/s PCIe")) {
            ++read_failures_;
            put(make_unavailable(id, "GT/s", "collector.gpu", "Velocidade PCIe não identificada",
                                 core::MetricStatus::Unavailable, mono, wall));
            return;
        }
        put(make_sample(id, value, "GT/s", "collector.gpu", mono, wall));
    };
    auto width = [&](const char* file, const char* id) {
        if (const auto text = linuxos::read_file(base + file, 64)) {
            const auto link = linuxos::trim(*text);
            unsigned lanes{};
            const auto end = link.data() + link.size();
            const auto parsed = std::from_chars(link.data(), end, lanes);
            if (parsed.ec == std::errc{} && parsed.ptr == end && lanes > 0) {
                put(make_sample(id, lanes, "lanes", "collector.gpu", mono, wall));
                return;
            }
        }
        ++read_failures_;
        put(make_unavailable(id, "lanes", "collector.gpu", "Largura PCIe não exposta",
                             core::MetricStatus::Unavailable, mono, wall));
    };
    speed("current_link_speed", "gpu.pcie.speed");
    width("current_link_width", "gpu.pcie.width");
    speed("max_link_speed", "gpu.pcie.speed_max");
    width("max_link_width", "gpu.pcie.width_max");
}

} // namespace perflens::collectors
