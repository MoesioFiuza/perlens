#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"

#include <chrono>
#include <utility>
#include <vector>

namespace perflens::collectors {

inline void replay_samples(core::TelemetrySnapshot& snapshot, const std::vector<core::MetricSample>& cached) {
    for (auto sample : cached) {
        sample.freshness = core::ObservationFreshness::Reused;
        snapshot.samples.insert_or_assign(sample.id, std::move(sample));
    }
}

inline bool inventory_due(std::chrono::steady_clock::time_point& last, std::chrono::steady_clock::time_point now) {
    if (last != std::chrono::steady_clock::time_point{} && now - last < std::chrono::seconds{30}) {
        return false;
    }
    last = now;
    return true;
}

} // namespace perflens::collectors
