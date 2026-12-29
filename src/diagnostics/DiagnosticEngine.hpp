#pragma once

#include "BuiltinRules.hpp"
#include "DiagnosticTypes.hpp"
#include "LuaRuntime.hpp"
#include "core/telemetry/TelemetrySnapshot.hpp"
#include "core/temporal/TemporalEngine.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::diagnostics {

class DiagnosticEngine {
public:
    static constexpr double kBudgetMs = 5.0;

    explicit DiagnosticEngine(bool demonstration);

    void evaluate(const core::TelemetrySnapshot& snapshot, const temporal::TemporalEngine& engine);
    void evaluate_frame(const core::TelemetrySnapshot& snapshot, const temporal::TemporalEngine& engine,
                        const FrameLuaContext& frame);

    [[nodiscard]] const std::vector<DiagnosticRecord>& records() const { return records_; }
    [[nodiscard]] const DiagnosticStats& stats() const { return stats_; }
    [[nodiscard]] int rule_count() const noexcept { return static_cast<int>(rules_.size()); }
    [[nodiscard]] std::string rule_manifest() const;

private:
    struct LoadedRule {
        RuleMeta meta;
        std::unique_ptr<LuaRuntime> lua;
        int consecutive_failures{0};
        bool disabled{false};
        std::int64_t next_due_ns{0};
        std::int64_t last_fire_ns{0};
    };

    struct EvalFrame {
        const core::TelemetrySnapshot* snapshot{nullptr};
        const temporal::TemporalEngine* engine{nullptr};
        const FrameLuaContext* frame_ctx{nullptr};
    };

    void load_rules(bool demonstration);
    void parse_meta(LoadedRule& rule);
    bool run_rule(LoadedRule& rule, const core::TelemetrySnapshot& snapshot,
                  const temporal::TemporalEngine& engine, std::int64_t now_ns,
                  std::vector<std::string>& seen, const FrameLuaContext* frame_ctx = nullptr);
    void close_missing(const std::vector<std::string>& seen, const std::vector<std::string>& ran,
                       std::int64_t now_ns);
    void install_ctx(lua_State* L, EvalFrame* frame);
    static int l_metric(lua_State* L);
    static int l_stats(lua_State* L);
    static int l_events(lua_State* L);
    static int l_correlation(lua_State* L);
    static int l_available(lua_State* L);
    static int l_coverage(lua_State* L);
    static int l_instrumentation(lua_State* L);
    static int l_processes(lua_State* L);
    static int l_storage(lua_State* L);
    static int l_entities(lua_State* L);
    static int l_frame_event(lua_State* L);
    static int l_region(lua_State* L);
    static EvalFrame* frame(lua_State* L);
    void upsert(DiagnosticRecord rec, std::int64_t now_ns, int cooldown_seconds);
    static std::string clip(std::string value);

    std::vector<LoadedRule> rules_;
    std::vector<DiagnosticRecord> records_;
    DiagnosticStats stats_;
    std::uint64_t tick_{0};
};

} // namespace perflens::diagnostics
