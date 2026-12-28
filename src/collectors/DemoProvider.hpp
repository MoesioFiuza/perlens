#pragma once

#include "core/telemetry/ITelemetryProvider.hpp"

#include <cstdint>

namespace perflens::collectors {

class DemoProvider final : public core::ITelemetryProvider {
public:
    DemoProvider();

    [[nodiscard]] std::string_view id() const noexcept override { return "demo"; }
    [[nodiscard]] core::CollectorCapabilities capabilities() const override;
    [[nodiscard]] core::TelemetrySnapshot collect() override;

private:
    std::uint64_t tick_{0};
};

} // namespace perflens::collectors
