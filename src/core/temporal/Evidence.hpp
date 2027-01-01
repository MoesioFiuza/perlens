#pragma once

#include "Correlation.hpp"
#include "Events.hpp"
#include "Statistics.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace perflens::temporal {

struct EvidencePack {
    std::int64_t window_start_ns{0};
    std::int64_t window_end_ns{0};
    int window_seconds{60};
    std::vector<std::string> metrics;
    std::vector<SeriesStats> stats;
    std::vector<TemporalEvent> events;
    std::vector<CorrelationResult> correlations;
    std::size_t stored_samples{0};
    std::vector<std::string> limitations;
    bool deferred{false};
    double engine_ms{0.0};
};

} // namespace perflens::temporal
