#pragma once

#include "MetricStatus.hpp"

#include <string>
#include <vector>

namespace perflens::core {

struct MetricDescriptor {
    std::string id;
    std::string label;
    std::string unit;
    std::string group;
    std::string source;
    double minimum{0.0};
    double maximum{100.0};
    bool rate{false};
};

} // namespace perflens::core
