#pragma once

#include "platform/linux/Counters.hpp"
#include "platform/linux/Parse.hpp"

#include <array>
#include <charconv>
#include <limits>
#include <optional>
#include <string_view>
#include <unistd.h>

namespace perflens::collectors::proc {

template <typename T>
inline std::optional<T> integer(std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    T value{};
    const auto end = token.data() + token.size();
    const auto result = std::from_chars(token.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        return std::nullopt;
    }
    return value;
}

// Match an entire key at the start of a line (e.g. write_bytes vs cancelled_write_bytes).
template <typename T = std::uint64_t>
inline std::optional<T> counter(std::string_view text, std::string_view key) {
    for (auto pos = text.find(key); pos != text.npos; pos = text.find(key, pos + 1)) {
        if (pos == 0 || text[pos - 1] == '\n') {
            auto line = text.substr(pos + key.size());
            line = platform::linuxos::trim(line.substr(0, line.find('\n')));
            return integer<T>(line.substr(0, line.find_first_of(" \t")));
        }
    }
    return std::nullopt;
}

// Views borrow the input buffer. Index zero after the final ')' is state (field 3).
struct Stat {
    std::int32_t pid{};
    std::string_view name;
    std::array<std::string_view, 22> fields{};
    std::uint64_t starttime{};
    std::optional<std::uint64_t> ticks;
};

inline std::optional<Stat> parse_stat(std::string_view text) {
    const auto open = text.find('(');
    const auto close = text.rfind(')');
    if (open == text.npos || close == text.npos || close <= open) {
        return std::nullopt;
    }
    const auto pid = integer<std::int32_t>(platform::linuxos::trim(text.substr(0, open)));
    if (!pid || *pid <= 0) {
        return std::nullopt;
    }
    Stat stat;
    stat.pid = *pid;
    stat.name = text.substr(open + 1, close - open - 1);
    text.remove_prefix(close + 1);
    for (auto& field : stat.fields) {
        const auto begin = text.find_first_not_of(" \t\r\n");
        if (begin == text.npos) {
            break;
        }
        text.remove_prefix(begin);
        field = text.substr(0, text.find_first_of(" \t\r\n"));
        text.remove_prefix(field.size());
    }
    const auto start = integer<std::uint64_t>(stat.fields[19]);
    if (!start || stat.fields[0].size() != 1) {
        return std::nullopt;
    }
    stat.starttime = *start;
    const auto utime = integer<std::uint64_t>(stat.fields[11]);
    const auto stime = integer<std::uint64_t>(stat.fields[12]);
    if (utime && stime && *utime <= std::numeric_limits<std::uint64_t>::max() - *stime) {
        stat.ticks = *utime + *stime;
    }
    return stat;
}

inline long ticks_per_second() {
    static const long hz = ::sysconf(_SC_CLK_TCK);
    return hz;
}

inline std::optional<double> cpu_percent(const platform::linuxos::CounterSample& previous,
                                         const platform::linuxos::CounterSample& current) {
    const auto rate = platform::linuxos::rate_per_second(previous, current);
    if (!rate || ticks_per_second() <= 0) {
        return std::nullopt;
    }
    return 100.0 * *rate / static_cast<double>(ticks_per_second());
}

} // namespace perflens::collectors::proc
