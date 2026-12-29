#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace perflens::diagnostics {

enum class DiagnosticLife : std::uint8_t {
    Active,
    Closed,
    Inconclusive
};

[[nodiscard]] inline const char* to_string(DiagnosticLife life) {
    switch (life) {
    case DiagnosticLife::Active:
        return "active";
    case DiagnosticLife::Closed:
        return "closed";
    case DiagnosticLife::Inconclusive:
        return "inconclusive";
    }
    return "active";
}

struct DiagnosticRecord {
    std::string rule_id;
    std::string entity;
    std::string title;
    std::string category;
    std::string observation;
    std::string hypothesis;
    std::string limitations;
    std::string investigate;
    std::vector<std::string> evidence;
    int window_seconds{60};
    std::int64_t start_ns{0};
    std::int64_t updated_ns{0};
    bool active{true};
    DiagnosticLife life{DiagnosticLife::Active};
    int rule_version{1};
};

struct RuleMeta {
    std::string id;
    std::string name;
    int version{1};
    std::string category;
    std::string description;
    std::vector<std::string> required_metrics;
    int window_seconds{60};
    int interval_seconds{5};
    int min_observations{8};
    int cooldown_seconds{20};
};

struct RuleTiming {
    std::string id;
    double duration_ms{0.0};
    int instructions{0};
    std::size_t memory{0};
    bool ran{false};
    bool deferred{false};
    bool failed{false};
    bool disabled{false};
    std::string error;
};

struct DiagnosticStats {
    double total_ms{0.0};
    bool deferred{false};
    int produced{0};
    int failed{0};
    int disabled{0};
    std::vector<RuleTiming> rules;
};

struct FrameRegionLua {
    std::string metric;
    std::size_t n{0};
    double median{0};
    double mean{0};
    bool complete{true};
};

struct FrameLuaContext {
    std::string kind;
    int window_seconds{5};
    bool posterior_complete{true};
    std::vector<FrameRegionLua> before;
    std::vector<FrameRegionLua> during;
    std::vector<FrameRegionLua> after;
};

} // namespace perflens::diagnostics
