#pragma once

#include <string_view>
#include <utility>
#include <vector>

namespace perflens::diagnostics {

[[nodiscard]] std::vector<std::pair<std::string_view, std::string_view>> builtin_rule_sources(bool demonstration);

} // namespace perflens::diagnostics
