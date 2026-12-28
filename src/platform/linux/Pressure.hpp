#pragma once

#include "Parse.hpp"

#include <optional>
#include <string_view>

namespace perflens::platform::linuxos {

struct PressureAverages {
    double some_avg10{0.0};
    double full_avg10{0.0};
    bool some{false};
    bool full{false};
};

[[nodiscard]] inline std::optional<double> parse_avg10(std::string_view line) {
    const auto pos = line.find("avg10=");
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    return parse_f64(line.substr(pos + 6));
}

[[nodiscard]] inline PressureAverages parse_pressure(std::string_view text) {
    PressureAverages out;
    std::size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const auto line = text.substr(start, end - start);
        if (line.rfind("some ", 0) == 0) {
            if (const auto v = parse_avg10(line)) {
                out.some_avg10 = *v;
                out.some = true;
            }
        } else if (line.rfind("full ", 0) == 0) {
            if (const auto v = parse_avg10(line)) {
                out.full_avg10 = *v;
                out.full = true;
            }
        }
        start = end + 1;
    }
    return out;
}

} // namespace perflens::platform::linuxos
