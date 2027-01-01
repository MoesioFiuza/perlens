#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <time.h>

namespace perflens::frames {
inline constexpr std::uint32_t magic = 0x31464c50; // PLF1, little endian
inline constexpr std::size_t max_targets = 8;
inline constexpr std::uint32_t truncated = 1;
inline constexpr std::uint32_t individual_results = 2;
inline constexpr std::uint32_t timings_sampled = 4;
inline constexpr std::uint32_t reconnect = 8;

struct Target {
    std::uint64_t swapchain{};
    std::uint32_t image{};
    std::int32_t result{};
};

struct Present {
    std::uint32_t tag{magic};
    std::uint16_t version{1};
    std::uint16_t size{240};
    std::uint32_t pid{};
    std::uint32_t flags{};
    std::uint64_t process_start{};
    std::uint64_t instance{}, device{}, queue{}, sequence{};
    std::uint64_t enter_ns{}, return_ns{}, previous_send_ns{}, dropped{};
    std::int32_t result{};
    std::uint32_t target_count{};
    std::array<Target, max_targets> targets{};
    std::uint64_t clock_cost_ns{};
    std::uint64_t previous_intercept_ns{};
};

inline std::uint64_t monotonic_ns() noexcept {
    timespec t{};
    if (::clock_gettime(CLOCK_MONOTONIC, &t) != 0) return 0;
    return std::uint64_t(t.tv_sec) * 1'000'000'000 + std::uint64_t(t.tv_nsec);
}

inline constexpr std::int32_t vk_success = 0;
inline constexpr std::int32_t vk_suboptimal = 1'000'001'003; // VK_SUBOPTIMAL_KHR

inline bool present_result_ok(std::int32_t result) noexcept {
    return result == vk_success || result == vk_suboptimal;
}

// pResults, quando presente, descreve cada alvo mesmo se o retorno agregado for erro.
// Sem pResults: um alvo herda o agregado; vários alvos só são conhecidos em SUCCESS.
// SUBOPTIMAL agregado com vários alvos e sem pResults permanece ambíguo.
inline bool present_target_known(const Present& p, unsigned i) noexcept {
    if (i >= p.target_count || (p.flags & truncated)) return false;
    if (p.flags & individual_results) return true;
    return p.target_count == 1 || p.result == vk_success;
}

inline bool present_target_valid(const Present& p, unsigned i) noexcept {
    return present_target_known(p, i) && present_result_ok(p.targets[i].result);
}
}
