#pragma once

#include <string>
#include <vector>

namespace perflens::core {

struct CollectorCapabilities {
    std::string provider_id;
    std::string provider_label;
    bool demonstration{false};
    bool read_only{true};
    bool requires_privileges{false};
    std::vector<std::string> implemented_groups;
    std::vector<std::string> unimplemented_groups;
};

} // namespace perflens::core
