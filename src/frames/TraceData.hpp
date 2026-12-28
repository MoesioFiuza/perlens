#pragma once

#include "Registry.hpp"
#include "sessions/Types.hpp"

namespace perflens::frames {
struct TraceStream {
    StreamKey key;
    std::string name;
    std::uint64_t first{}, last{}, count{}, covered{};
    bool inactive{}, ended{};
};
struct TraceData {
    std::vector<TraceStream> streams;
    Registry::Series series;
    std::vector<FrameEvent> events;
    std::vector<sessions::FrameObservation> observations;
    std::optional<Registry::Series::Point> inspected;
    std::uint64_t received{}, invalid{}, excluded{}, missing{}, dropped{}, origin{};
    std::uint64_t analysis_ns{}, receiver_cpu_ns{}, peak_stage{};
    bool limited{};
};
}
