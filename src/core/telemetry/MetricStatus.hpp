#pragma once

#include <string_view>

namespace perflens::core {

enum class MetricStatus {
    Available,
    Unavailable,
    Unsupported,
    PermissionDenied,
    Stale,
    Error
};

[[nodiscard]] constexpr std::string_view to_string(MetricStatus status) noexcept {
    switch (status) {
    case MetricStatus::Available:
        return "available";
    case MetricStatus::Unavailable:
        return "unavailable";
    case MetricStatus::Unsupported:
        return "unsupported";
    case MetricStatus::PermissionDenied:
        return "permission-denied";
    case MetricStatus::Stale:
        return "stale";
    case MetricStatus::Error:
        return "error";
    }
    return "unavailable";
}

} // namespace perflens::core
