#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace perflens::sessions {

inline std::string json_escape(std::string_view in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

inline std::string json_object(const std::vector<std::pair<std::string, std::string>>& fields) {
    std::string out = "{";
    bool first = true;
    for (const auto& [k, v] : fields) {
        if (!first) {
            out += ',';
        }
        first = false;
        out += '"';
        out += json_escape(k);
        out += "\":\"";
        out += json_escape(v);
        out += '"';
    }
    out += '}';
    return out;
}

} // namespace perflens::sessions
