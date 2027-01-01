#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace perflens::core {

struct HardwareDevice {
    std::string id;
    std::string kind;
    std::string name;
    std::string vendor;
    std::string driver;
    std::string notes;
};

enum class TopologyKind : std::uint8_t {
    Machine,
    Package,
    Die,
    Ccd,
    Core,
    Thread,
    Cache,
    Unknown
};

struct TopologyNode {
    std::string id;
    TopologyKind kind{TopologyKind::Unknown};
    std::string label;
    int logical_index{-1};
    std::vector<TopologyNode> children;
};

struct HardwareTopology {
    TopologyNode root;
};

[[nodiscard]] constexpr std::string_view to_string(TopologyKind kind) noexcept {
    switch (kind) {
    case TopologyKind::Machine:
        return "machine";
    case TopologyKind::Package:
        return "package";
    case TopologyKind::Die:
        return "die";
    case TopologyKind::Ccd:
        return "ccd";
    case TopologyKind::Core:
        return "core";
    case TopologyKind::Thread:
        return "thread";
    case TopologyKind::Cache:
        return "cache";
    case TopologyKind::Unknown:
        return "unknown";
    }
    return "unknown";
}

} // namespace perflens::core
