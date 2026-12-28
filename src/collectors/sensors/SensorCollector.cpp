#include "SensorCollector.hpp"

#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"

#include <charconv>
#include <filesystem>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;
namespace fs = std::filesystem;

namespace {

std::string read_trim(const std::string& path) {
    const auto text = linuxos::read_file(path, 128);
    if (!text) {
        return {};
    }
    return std::string(linuxos::trim(*text));
}

bool parse_channel(std::string_view name, std::string& prefix, int& index) {
    if (!name.ends_with("_input")) {
        return false;
    }
    const auto stem = name.substr(0, name.size() - 6);
    std::size_t i = stem.size();
    while (i > 0 && stem[i - 1] >= '0' && stem[i - 1] <= '9') {
        --i;
    }
    if (i == 0 || i == stem.size()) {
        return false;
    }
    prefix = std::string(stem.substr(0, i));
    const auto digits = stem.substr(i);
    int value = 0;
    const auto* first = digits.data();
    const auto* last = first + digits.size();
    if (std::from_chars(first, last, value).ec != std::errc{}) {
        return false;
    }
    index = value;
    return true;
}

std::string basename_of(const std::string& path) {
    const auto slash = path.find_last_of('/');
    if (slash == std::string::npos || slash + 1 >= path.size()) {
        return path;
    }
    return path.substr(slash + 1);
}

} // namespace

void SensorCollector::refresh_inventory() {
    channels_.clear();
    for (const auto& name : linuxos::list_directory("/sys/class/hwmon")) {
        if (name.rfind("hwmon", 0) != 0) {
            continue;
        }
        const auto hwmon = std::string("/sys/class/hwmon/") + name;
        auto chip = read_trim(hwmon + "/name");
        if (chip.empty()) {
            chip = name;
        }
        std::string device_path;
        std::error_code ec;
        const auto linked = fs::read_symlink(hwmon + "/device", ec);
        if (!ec) {
            device_path = linked.filename().string();
            if (device_path.empty() || device_path == ".") {
                device_path = linked.parent_path().filename().string();
            }
        }
        std::string controller;
        if (!ec) {
            auto cur = fs::weakly_canonical(fs::path(hwmon) / "device", ec);
            for (int i = 0; i < 8 && !ec; ++i) {
                const auto base = cur.filename().string();
                if (base.rfind("nvme", 0) == 0 || base.rfind("pci", 0) == 0 || base.rfind("0000:", 0) == 0) {
                    controller = base;
                    break;
                }
                const auto parent = cur.parent_path();
                if (parent == cur) {
                    break;
                }
                cur = parent;
            }
        }
        if (device_path.empty()) {
            device_path = chip;
        }
        if (controller.empty()) {
            controller = device_path;
        }
        for (const auto& entry : linuxos::list_directory(hwmon.c_str())) {
            std::string prefix;
            int index = 0;
            if (!parse_channel(entry, prefix, index)) {
                continue;
            }
            Channel ch;
            ch.input_path = hwmon + "/" + entry;
            ch.prefix = prefix;
            ch.index = index;
            ch.chip = chip;
            ch.hwmon = name;
            ch.device = device_path;
            ch.controller = controller;
            ch.origin = "hwmon";
            if (prefix == "temp") {
                ch.kind = "temp";
                ch.unit = "°C";
                ch.scale = 0.001;
            } else if (prefix == "fan") {
                ch.kind = "fan";
                ch.unit = "RPM";
            } else if (prefix == "power") {
                ch.kind = "power";
                ch.unit = "W";
                ch.scale = 1.0 / 1'000'000.0;
            } else if (prefix == "in") {
                ch.kind = "voltage";
                ch.unit = "V";
                ch.scale = 0.001;
            } else {
                continue;
            }
            ch.label = read_trim(hwmon + "/" + prefix + std::to_string(index) + "_label");
            if (ch.label.empty()) {
                ch.label = chip + " " + prefix + std::to_string(index);
            }
            const auto crit = linuxos::read_file(hwmon + "/" + prefix + std::to_string(index) + "_crit", 64);
            if (crit) {
                if (const auto c = linuxos::parse_f64(*crit)) {
                    ch.crit = *c * ch.scale;
                    ch.has_crit = true;
                }
            }
            channels_.push_back(std::move(ch));
        }
    }
    for (const auto& name : linuxos::list_directory("/sys/class/thermal")) {
        if (name.rfind("thermal_zone", 0) != 0) {
            continue;
        }
        Channel ch;
        ch.input_path = std::string("/sys/class/thermal/") + name + "/temp";
        ch.kind = "temp";
        ch.unit = "°C";
        ch.scale = 0.001;
        ch.chip = name;
        ch.hwmon = name;
        ch.origin = "thermal";
        ch.device = name;
        ch.controller = read_trim(std::string("/sys/class/thermal/") + name + "/type");
        if (ch.controller.empty()) {
            ch.controller = name;
        }
        ch.label = ch.controller;
        ch.prefix = "temp";
        ch.index = 0;
        channels_.push_back(std::move(ch));
    }
}

void SensorCollector::collect(core::TelemetrySnapshot& snapshot) {
    const auto now = std::chrono::steady_clock::now();
    if (channels_.empty() || now - inventory_ts_ > std::chrono::seconds(30)) {
        refresh_inventory();
        inventory_ts_ = now;
    }
    snapshot.sensors.reserve(channels_.size() + 8);
    for (const auto& ch : channels_) {
        const auto text = linuxos::read_file(ch.input_path, 64);
        if (!text) {
            continue;
        }
        const auto value = linuxos::parse_f64(*text);
        if (!value) {
            continue;
        }
        core::SensorView view;
        view.id = ch.chip + "." + ch.hwmon + "." + ch.prefix + std::to_string(ch.index);
        view.device = ch.device;
        view.origin = ch.origin;
        view.hwmon = ch.hwmon;
        view.controller = ch.controller;
        view.kind = ch.kind;
        view.unit = ch.unit;
        view.value = *value * ch.scale;
        view.label = ch.label;
        view.crit = ch.crit;
        view.has_crit = ch.has_crit;
        view.status = core::MetricStatus::Available;
        snapshot.sensors.push_back(std::move(view));
    }
}

} // namespace perflens::collectors
