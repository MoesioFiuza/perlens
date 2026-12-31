#pragma once

#include <algorithm>
#include <cctype>
#include <string_view>

namespace perflens::apps {

// steam:<appid decimal> | native:<uuid> | epic:<app_name Legendary>
inline bool valid_app_id(std::string_view id) noexcept {
    if (id.size() > 80) {
        return false;
    }
    auto rest = [&](std::string_view prefix) {
        return id.size() > prefix.size() ? id.substr(prefix.size()) : std::string_view{};
    };
    if (id.starts_with("steam:")) {
        const auto n = rest("steam:");
        return !n.empty() && n.size() <= 10
            && std::all_of(n.begin(), n.end(), [](unsigned char c) { return std::isdigit(c); });
    }
    if (id.starts_with("native:")) {
        const auto n = rest("native:");
        return !n.empty()
            && std::all_of(n.begin(), n.end(), [](unsigned char c) { return std::isalnum(c) || c == '-'; });
    }
    if (id.starts_with("epic:")) {
        const auto n = rest("epic:");
        return !n.empty() && n.size() <= 64
            && std::all_of(n.begin(), n.end(), [](unsigned char c) {
                   return std::isalnum(c) || c == '-' || c == '_' || c == '.';
               });
    }
    return false;
}

inline const char* origin_store(std::string_view id) noexcept {
    if (id.starts_with("steam:")) return "Steam";
    if (id.starts_with("epic:")) return "Epic Games";
    if (id.starts_with("native:")) return "Nativa";
    return "";
}

} // namespace perflens::apps
