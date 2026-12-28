#pragma once

#include "Types.hpp"
#include "core/telemetry/TelemetrySnapshot.hpp"
#include "platform/linux/SystemIdentity.hpp"

#include <string>

namespace perflens::sessions {

[[nodiscard]] std::string build_fingerprint(const core::TelemetrySnapshot& snapshot,
                                            const platform::linuxos::SystemIdentity& identity,
                                            const WorkloadMeta& workload,
                                            std::string_view qt_version,
                                            bool demonstration);

[[nodiscard]] std::string hardware_summary(const core::TelemetrySnapshot& snapshot);

} // namespace perflens::sessions
