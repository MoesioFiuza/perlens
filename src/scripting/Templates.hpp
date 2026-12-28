#pragma once

#include <string_view>
#include <vector>

namespace perflens::scripting {

struct TemplateScript {
    std::string_view id;
    std::string_view name;
    std::string_view note;
    std::string_view source;
};

[[nodiscard]] const std::vector<TemplateScript>& templates();

} // namespace perflens::scripting
