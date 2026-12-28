#pragma once

#include "core/telemetry/MetricSample.hpp"

#include <chrono>
#include <string>
#include <utility>

namespace perflens::collectors {

inline core::MetricSample make_sample(std::string id,
                                      double value,
                                      std::string unit,
                                      std::string source,
                                      std::chrono::steady_clock::time_point mono,
                                      std::chrono::system_clock::time_point wall) {
    core::MetricSample sample;
    sample.id = std::move(id);
    sample.value = value;
    sample.unit = std::move(unit);
    sample.source = std::move(source);
    sample.status = core::MetricStatus::Available;
    sample.monotonic_ts = mono;
    sample.wall_ts = wall;
    sample.freshness = core::ObservationFreshness::Fresh;
    return sample;
}

inline core::MetricSample make_unavailable(std::string id,
                                           std::string unit,
                                           std::string source,
                                           std::string reason,
                                           core::MetricStatus status,
                                           std::chrono::steady_clock::time_point mono,
                                           std::chrono::system_clock::time_point wall) {
    core::MetricSample sample;
    sample.id = std::move(id);
    sample.unit = std::move(unit);
    sample.source = std::move(source);
    sample.status = status;
    sample.unavailable_reason = std::move(reason);
    sample.monotonic_ts = mono;
    sample.wall_ts = wall;
    sample.freshness = status == core::MetricStatus::Stale ? core::ObservationFreshness::Stale
                                                          : core::ObservationFreshness::Fresh;
    return sample;
}

} // namespace perflens::collectors
