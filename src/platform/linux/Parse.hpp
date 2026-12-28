#pragma once

#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>
#include <system_error>

namespace perflens::platform::linuxos {

[[nodiscard]] inline std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

template <typename T>
[[nodiscard]] inline std::optional<T> parse_number(std::string_view text) {
    text = trim(text);
    if (text.empty()) {
        return std::nullopt;
    }
    T value{};
    const auto* begin = text.data();
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc{} || result.ptr == begin) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] inline std::optional<std::uint64_t> parse_u64(std::string_view text) {
    return parse_number<std::uint64_t>(text);
}

[[nodiscard]] inline std::optional<std::int64_t> parse_i64(std::string_view text) {
    return parse_number<std::int64_t>(text);
}

[[nodiscard]] inline std::optional<double> parse_f64(std::string_view text) {
    text = trim(text);
    if (text.empty()) {
        return std::nullopt;
    }
    double value = 0;
    const auto* begin = text.data();
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc{} || result.ptr == begin) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] inline std::optional<std::uint64_t> parse_u64_token(std::string_view line, std::size_t index) {
    std::size_t current = 0;
    std::size_t start = 0;
    while (start < line.size()) {
        while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) {
            ++start;
        }
        if (start >= line.size()) {
            break;
        }
        auto end = start;
        while (end < line.size() && line[end] != ' ' && line[end] != '\t') {
            ++end;
        }
        if (current == index) {
            return parse_u64(line.substr(start, end - start));
        }
        ++current;
        start = end;
    }
    return std::nullopt;
}

} // namespace perflens::platform::linuxos
