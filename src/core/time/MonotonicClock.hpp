#pragma once

#include <chrono>
#include <cstdint>
#include <ctime>
#include <string>

namespace perflens::core {

// Representação canónica: nanossegundos desde a época de CLOCK_MONOTONIC.
// No glibc/libstdc++ de Linux, std::chrono::steady_clock usa essa mesma origem
// (não CLOCK_MONOTONIC_RAW nem CLOCK_BOOTTIME). A coincidência é verificada
// por sandwich, não assumida só pelo tipo.

[[nodiscard]] inline std::int64_t monotonic_ns(std::chrono::steady_clock::time_point t) noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}

[[nodiscard]] inline std::uint64_t clock_monotonic_ns() noexcept {
    timespec t{};
    if (::clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
        return 0;
    }
    return static_cast<std::uint64_t>(t.tv_sec) * 1'000'000'000ull + static_cast<std::uint64_t>(t.tv_nsec);
}

struct ClockDomainCheck {
    std::int64_t steady_before_ns{0};
    std::uint64_t clock_gettime_ns{0};
    std::int64_t steady_after_ns{0};
    std::int64_t spread_ns{0};
    bool same_domain{false};
    std::string note;
};

[[nodiscard]] inline ClockDomainCheck check_clock_domain() noexcept {
    ClockDomainCheck out;
    const auto before = std::chrono::steady_clock::now();
    out.clock_gettime_ns = clock_monotonic_ns();
    const auto after = std::chrono::steady_clock::now();
    out.steady_before_ns = monotonic_ns(before);
    out.steady_after_ns = monotonic_ns(after);
    out.spread_ns = out.steady_after_ns - out.steady_before_ns;
    out.same_domain = out.clock_gettime_ns != 0 && out.steady_before_ns <= static_cast<std::int64_t>(out.clock_gettime_ns) &&
                      static_cast<std::int64_t>(out.clock_gettime_ns) <= out.steady_after_ns;
    if (out.same_domain) {
        out.note = "CLOCK_MONOTONIC e steady_clock partilham época e unidade (ns). "
                   "Origem da sessão: primeiro tick persistido. Pausas não param o relógio. "
                   "Replay usa timestamps gravados, não uma nova época.";
    } else {
        out.note = "CLOCK_MONOTONIC e steady_clock não coincidiram no sandwich; alinhamento recusado.";
    }
    return out;
}

} // namespace perflens::core
