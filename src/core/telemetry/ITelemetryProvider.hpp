#pragma once

#include "TelemetrySnapshot.hpp"

#include <string_view>

namespace perflens::core {

class ITelemetryProvider {
public:
    virtual ~ITelemetryProvider() = default;

    [[nodiscard]] virtual std::string_view id() const noexcept = 0;
    [[nodiscard]] virtual CollectorCapabilities capabilities() const = 0;
    [[nodiscard]] virtual TelemetrySnapshot collect() = 0;
};

} // namespace perflens::core
