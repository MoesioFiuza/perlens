#pragma once

#include "Observation.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace perflens::temporal {

enum class EventType {
    Spike,
    Drop,
    SustainedShift,
    Instability,
    ThresholdCross,
    BaselineDeviation,
    PressurePeriod,
    CollectionGap
};

[[nodiscard]] inline const char* to_string(EventType type) {
    switch (type) {
    case EventType::Spike:
        return "spike";
    case EventType::Drop:
        return "drop";
    case EventType::SustainedShift:
        return "sustained_shift";
    case EventType::Instability:
        return "instability";
    case EventType::ThresholdCross:
        return "threshold";
    case EventType::BaselineDeviation:
        return "baseline_deviation";
    case EventType::PressurePeriod:
        return "pressure";
    case EventType::CollectionGap:
        return "collection_gap";
    }
    return "spike";
}

struct TemporalEvent {
    std::string id;
    EventType type{EventType::Spike};
    std::string metric;
    std::string entity;
    std::int64_t start_ns{0};
    std::int64_t end_ns{0};
    bool active{true};
    double observed{0.0};
    double baseline{0.0};
    double threshold{0.0};
    std::string evidence;
    bool insufficient{false};
};

} // namespace perflens::temporal
