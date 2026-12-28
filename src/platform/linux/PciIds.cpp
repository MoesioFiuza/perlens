#include "PciIds.hpp"

#include "Parse.hpp"
#include "ReadFile.hpp"

#include <cctype>
#include <mutex>
#include <unordered_map>

namespace perflens::platform::linuxos {
namespace {

std::string normalize_id(std::string_view raw) {
    raw = trim(raw);
    if (raw.size() >= 2 && raw[0] == '0' && (raw[1] == 'x' || raw[1] == 'X')) {
        raw = raw.substr(2);
    }
    std::string out;
    out.reserve(4);
    for (char c : raw) {
        if (std::isxdigit(static_cast<unsigned char>(c))) {
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    while (out.size() < 4) {
        out.insert(out.begin(), '0');
    }
    if (out.size() > 4) {
        out = out.substr(out.size() - 4);
    }
    return out;
}

std::string lookup_in_file(const char* path, const std::string& vendor, const std::string& device) {
    const auto text = read_file(path, 4 * 1024 * 1024);
    if (!text) {
        return {};
    }
    bool in_vendor = false;
    std::string line;
    line.reserve(128);
    for (char c : *text) {
        if (c != '\n') {
            line.push_back(c);
            continue;
        }
        if (!line.empty() && line[0] != '#' && line[0] != '\t' && line.size() >= 4) {
            in_vendor = std::string_view(line).substr(0, 4) == vendor;
        } else if (in_vendor && line.size() >= 5 && line[0] == '\t' && line[1] != '\t') {
            const auto id = trim(std::string_view(line).substr(1, 4));
            if (id == device) {
                const auto rest = line.find_first_not_of(" \t", 5);
                if (rest != std::string::npos) {
                    return std::string(trim(std::string_view(line).substr(rest)));
                }
            }
        } else if (in_vendor && !line.empty() && line[0] != '\t' && line[0] != '#') {
            in_vendor = false;
        }
        line.clear();
    }
    return {};
}

} // namespace

std::string lookup_pci_device(std::string_view vendor_hex, std::string_view device_hex) {
    const auto vendor = normalize_id(vendor_hex);
    const auto device = normalize_id(device_hex);
    if (vendor.size() != 4 || device.size() != 4) {
        return {};
    }
    static std::mutex mutex;
    static std::unordered_map<std::string, std::string> cache;
    const auto key = vendor + ":" + device;
    std::lock_guard lock(mutex);
    if (const auto it = cache.find(key); it != cache.end()) {
        return it->second;
    }
    std::string name = lookup_in_file("/usr/share/hwdata/pci.ids", vendor, device);
    if (name.empty()) {
        name = lookup_in_file("/usr/share/misc/pci.ids", vendor, device);
    }
    cache.emplace(key, name);
    return name;
}

} // namespace perflens::platform::linuxos
