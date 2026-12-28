#pragma once

#include <string>
#include <vector>

namespace perflens::scripting {

struct ApiSymbol {
    std::string name;
    std::string signature;
    std::string returns;
    std::string notes;
};

struct MetricHint {
    std::string id;
    std::string unit;
    std::string notes;
};

[[nodiscard]] std::vector<ApiSymbol> public_api_v1();
[[nodiscard]] std::vector<MetricHint> documented_metrics();

} // namespace perflens::scripting
