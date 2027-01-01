#pragma once

#include "Registry.hpp"
#include "sessions/Types.hpp"

namespace perflens::frames {
struct TraceStream {
    StreamKey key;
    std::string name;
    std::uint64_t first{}, last{}, count{}, covered{};
    double fps{}, mean_ms{};
    std::uint64_t missing{}, dropped{};
    bool inactive{}, ended{};
};
struct TraceData {
    std::vector<TraceStream> streams;
    Registry::Series series;
    std::vector<FrameEvent> events;
    std::vector<sessions::FrameObservation> observations;
    std::optional<Registry::Series::Point> inspected;
    std::uint64_t datagrams{}, received{}, invalid{}, excluded{}, missing{}, dropped{}, origin{};
    std::uint64_t bad_cred{}, identity_mismatch{}, protocol_error{}, identity_unverified{};
    std::uint64_t analysis_ns{}, receiver_cpu_ns{}, peak_stage{};
    bool limited{};
};
}
