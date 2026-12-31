#include "DiagnosticEngine.hpp"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include <algorithm>
#include <chrono>
#include <sstream>
#include <string_view>

namespace perflens::diagnostics {
namespace {

std::string lua_str(lua_State* L, int idx) {
    std::size_t len = 0;
    const char* s = lua_tolstring(L, idx, &len);
    if (s == nullptr) {
        return {};
    }
    if (len > 2048) {
        len = 2048;
    }
    return {s, len};
}

std::string field_str(lua_State* L, int table, const char* key) {
    lua_getfield(L, table, key);
    auto out = lua_str(L, -1);
    lua_pop(L, 1);
    return out;
}

int self_off(lua_State* L) {
    return lua_istable(L, 1) ? 1 : 0;
}

int field_int(lua_State* L, int table, const char* key, int fallback) {
    lua_getfield(L, table, key);
    int out = fallback;
    if (lua_isnumber(L, -1)) {
        out = static_cast<int>(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);
    return out;
}

} // namespace

DiagnosticEngine::DiagnosticEngine(bool demonstration) {
    load_rules(demonstration);
}

std::string DiagnosticEngine::rule_manifest() const {
    std::ostringstream out;
    for (std::size_t i = 0; i < rules_.size(); ++i) {
        if (i != 0) {
            out << ';';
        }
        out << rules_[i].meta.id << '@' << rules_[i].meta.version;
    }
    return out.str();
}

std::string DiagnosticEngine::clip(std::string value) {
    if (value.size() > 2048) {
        value.resize(2048);
    }
    return value;
}

DiagnosticEngine::EvalFrame* DiagnosticEngine::frame(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "perflens.frame");
    auto* f = static_cast<EvalFrame*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return f;
}

void DiagnosticEngine::load_rules(bool demonstration) {
    for (const auto& [name, source] : builtin_rule_sources(demonstration)) {
        LoadedRule rule;
        rule.lua = std::make_unique<LuaRuntime>();
        if (!rule.lua->valid() || !rule.lua->load_source(name, source)) {
            continue;
        }
        if (!lua_istable(rule.lua->state(), -1)) {
            lua_pop(rule.lua->state(), 1);
            continue;
        }
        lua_setfield(rule.lua->state(), LUA_REGISTRYINDEX, "perflens.rule");
        parse_meta(rule);
        if (!rule.meta.id.empty()) {
            rules_.push_back(std::move(rule));
        }
    }
}

void DiagnosticEngine::parse_meta(LoadedRule& rule) {
    auto* L = rule.lua->state();
    lua_getfield(L, LUA_REGISTRYINDEX, "perflens.rule");
    rule.meta.id = field_str(L, -1, "id");
    rule.meta.name = field_str(L, -1, "name");
    rule.meta.category = field_str(L, -1, "category");
    rule.meta.description = field_str(L, -1, "description");
    rule.meta.version = field_int(L, -1, "version", 1);
    rule.meta.window_seconds = field_int(L, -1, "window_seconds", 60);
    rule.meta.interval_seconds = field_int(L, -1, "interval_seconds", 5);
    rule.meta.min_observations = field_int(L, -1, "min_observations", 8);
    rule.meta.cooldown_seconds = field_int(L, -1, "cooldown_seconds", 20);
    lua_getfield(L, -1, "required_metrics");
    if (lua_istable(L, -1)) {
        const auto n = lua_rawlen(L, -1);
        for (int i = 1; i <= static_cast<int>(n); ++i) {
            lua_rawgeti(L, -1, i);
            auto id = lua_str(L, -1);
            if (!id.empty()) {
                rule.meta.required_metrics.push_back(std::move(id));
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 2);
}

int DiagnosticEngine::l_metric(lua_State* L) {
    auto* f = frame(L);
    const auto id = luaL_checkstring(L, 1 + self_off(L));
    const auto* sample = core::find_sample(*f->snapshot, id);
    if (sample == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    lua_pushstring(L, sample->id.c_str());
    lua_setfield(L, -2, "id");
    lua_pushboolean(L, sample->ingestible() ? 1 : 0);
    lua_setfield(L, -2, "available");
    lua_pushlstring(L, core::to_string(sample->status).data(), core::to_string(sample->status).size());
    lua_setfield(L, -2, "status");
    lua_pushlstring(L, core::to_string(sample->freshness).data(),
                    core::to_string(sample->freshness).size());
    lua_setfield(L, -2, "freshness");
    lua_pushstring(L, sample->unit.c_str());
    lua_setfield(L, -2, "unit");
    if (sample->ingestible()) {
        lua_pushnumber(L, sample->value);
        lua_setfield(L, -2, "value");
    } else {
        lua_pushnil(L);
        lua_setfield(L, -2, "value");
    }
    lua_pushstring(L, sample->unavailable_reason.c_str());
    lua_setfield(L, -2, "reason");
    return 1;
}

int DiagnosticEngine::l_stats(lua_State* L) {
    auto* f = frame(L);
    const auto id = luaL_checkstring(L, 1 + self_off(L));
    const temporal::SeriesStats* found = nullptr;
    for (const auto& st : f->engine->live_evidence().stats) {
        if (st.metric_id == id) {
            found = &st;
            break;
        }
    }
    if (found == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    lua_pushinteger(L, static_cast<lua_Integer>(found->n));
    lua_setfield(L, -2, "n");
    lua_pushboolean(L, found->sufficient ? 1 : 0);
    lua_setfield(L, -2, "sufficient");
    if (!found->sufficient) return 1;
    lua_pushnumber(L, found->mean);
    lua_setfield(L, -2, "mean");
    lua_pushnumber(L, found->median);
    lua_setfield(L, -2, "median");
    lua_pushnumber(L, found->max);
    lua_setfield(L, -2, "max");
    lua_pushnumber(L, found->min);
    lua_setfield(L, -2, "min");
    lua_pushnumber(L, found->ewma);
    lua_setfield(L, -2, "ewma");
    if (found->trend_valid) lua_pushnumber(L, found->slope_per_s); else lua_pushnil(L);
    lua_setfield(L, -2, "slope");
    lua_pushboolean(L, found->p95_valid ? 1 : 0);
    lua_setfield(L, -2, "p95_valid");
    lua_pushboolean(L, found->p99_valid ? 1 : 0);
    lua_setfield(L, -2, "p99_valid");
    if (found->p95_valid) {
        lua_pushnumber(L, found->p95);
        lua_setfield(L, -2, "p95");
    }
    lua_pushstring(L, found->p99_limitation.c_str());
    lua_setfield(L, -2, "p99_limitation");
    return 1;
}

int DiagnosticEngine::l_events(lua_State* L) {
    auto* f = frame(L);
    const char* metric = luaL_optstring(L, 1 + self_off(L), nullptr);
    lua_newtable(L);
    int i = 1;
    for (const auto& ev : f->engine->live_evidence().events) {
        if (ev.insufficient) continue;
        if (metric != nullptr && ev.metric != metric) {
            continue;
        }
        lua_newtable(L);
        lua_pushstring(L, temporal::to_string(ev.type));
        lua_setfield(L, -2, "type");
        lua_pushstring(L, ev.metric.c_str());
        lua_setfield(L, -2, "metric");
        lua_pushboolean(L, ev.active ? 1 : 0);
        lua_setfield(L, -2, "active");
        lua_pushnumber(L, ev.observed);
        lua_setfield(L, -2, "observed");
        lua_rawseti(L, -2, i++);
        if (i > 24) {
            break;
        }
    }
    return 1;
}

int DiagnosticEngine::l_correlation(lua_State* L) {
    auto* f = frame(L);
    const int o = self_off(L);
    const auto a = luaL_checkstring(L, 1 + o);
    const auto b = luaL_checkstring(L, 2 + o);
    for (const auto& c : f->engine->live_evidence().correlations) {
        if (c.metric_a == a && c.metric_b == b) {
            lua_newtable(L);
            lua_pushboolean(L, c.valid ? 1 : 0);
            lua_setfield(L, -2, "valid");
            if (c.valid) lua_pushnumber(L, c.pearson); else lua_pushnil(L);
            lua_setfield(L, -2, "pearson");
            if (c.valid) lua_pushnumber(L, c.spearman); else lua_pushnil(L);
            lua_setfield(L, -2, "spearman");
            if (c.valid && c.lag_steps) lua_pushinteger(L, c.lag_steps); else lua_pushnil(L);
            lua_setfield(L, -2, "lag");
            lua_pushinteger(L, static_cast<lua_Integer>(c.pairs));
            lua_setfield(L, -2, "pairs");
            lua_pushstring(L, c.reason.c_str());
            lua_setfield(L, -2, "reason");
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int DiagnosticEngine::l_available(lua_State* L) {
    auto* f = frame(L);
    const auto* sample = core::find_sample(*f->snapshot, luaL_checkstring(L, 1 + self_off(L)));
    lua_pushboolean(L, sample && sample->ingestible() ? 1 : 0);
    return 1;
}

int DiagnosticEngine::l_coverage(lua_State* L) {
    auto* f = frame(L);
    const auto id = luaL_checkstring(L, 1 + self_off(L));
    lua_newtable(L);
    for (const auto& st : f->engine->live_evidence().stats) {
        if (st.metric_id == id) {
            lua_pushinteger(L, static_cast<lua_Integer>(st.n));
            lua_setfield(L, -2, "n");
            lua_pushboolean(L, st.sufficient ? 1 : 0);
            lua_setfield(L, -2, "sufficient");
            return 1;
        }
    }
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "n");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "sufficient");
    return 1;
}

int DiagnosticEngine::l_instrumentation(lua_State* L) {
    auto* f = frame(L);
    lua_newtable(L);
    lua_pushnumber(L, f->snapshot->stats.total_duration_ms);
    lua_setfield(L, -2, "collect_ms");
    lua_pushnumber(L, f->snapshot->stats.engine_duration_ms);
    lua_setfield(L, -2, "engine_ms");
    lua_pushinteger(L, static_cast<lua_Integer>(f->snapshot->stats.dropped_snapshots));
    lua_setfield(L, -2, "dropped");
    lua_pushboolean(L, f->snapshot->stats.self_cpu_available ? 1 : 0);
    lua_setfield(L, -2, "self_cpu_available");
    if (f->snapshot->stats.self_cpu_available) lua_pushnumber(L, f->snapshot->stats.self_cpu_percent);
    else lua_pushnil(L);
    lua_setfield(L, -2, "self_cpu");
    return 1;
}

int DiagnosticEngine::l_processes(lua_State* L) {
    auto* f = frame(L);
    std::vector<const core::ProcessRecord*> procs;
    for (const auto& p : f->snapshot->processes)
        if (p.status == core::MetricStatus::Available && p.cpu_available && !p.reused
            && std::isfinite(p.cpu_percent)) procs.push_back(&p);
    std::partial_sort(procs.begin(), procs.begin() + std::min<std::size_t>(8, procs.size()), procs.end(),
                      [](auto a, auto b) { return a->cpu_percent > b->cpu_percent; });
    lua_newtable(L);
    int i = 1;
    for (const auto* process : procs) {
        const auto& p = *process;
        lua_newtable(L);
        lua_pushinteger(L, p.pid);
        lua_setfield(L, -2, "pid");
        lua_pushinteger(L, static_cast<lua_Integer>(p.starttime));
        lua_setfield(L, -2, "starttime");
        lua_pushstring(L, p.name.c_str());
        lua_setfield(L, -2, "name");
        lua_pushnumber(L, p.cpu_percent);
        lua_setfield(L, -2, "cpu");
        if (p.memory_bytes >= 0) lua_pushnumber(L, p.memory_bytes); else lua_pushnil(L);
        lua_setfield(L, -2, "memory");
        lua_rawseti(L, -2, i++);
        if (i > 8) {
            break;
        }
    }
    return 1;
}

int DiagnosticEngine::l_storage(lua_State* L) {
    auto* f = frame(L);
    lua_newtable(L);
    int i = 1;
    for (const auto& d : f->snapshot->storage) {
        if (d.kind != "disk" || d.status != core::MetricStatus::Available) {
            continue;
        }
        lua_newtable(L);
        lua_pushstring(L, d.id.c_str());
        lua_setfield(L, -2, "id");
        auto field = [&](const char* key, double value) {
            if (!std::isfinite(value) || value < 0) return;
            lua_pushnumber(L, value);
            lua_setfield(L, -2, key);
        };
        if (d.queue_depth >= 0 || d.busy_ratio_raw >= 0 || d.busy_ratio >= 0) {
            field("read_iops", d.read_iops);
            field("write_iops", d.write_iops);
        }
        field("queue_depth", d.queue_depth);
        field("busy_percent", d.busy_ratio);
        field("busy_percent_raw", d.busy_ratio_raw);
        field("read_latency_ms", d.read_latency_ms);
        lua_rawseti(L, -2, i++);
        if (i > 8) {
            break;
        }
    }
    return 1;
}

void DiagnosticEngine::install_ctx(lua_State* L, EvalFrame* eval) {
    lua_pushlightuserdata(L, eval);
    lua_setfield(L, LUA_REGISTRYINDEX, "perflens.frame");
    lua_newtable(L);
    lua_pushcfunction(L, l_metric);
    lua_setfield(L, -2, "metric");
    lua_pushcfunction(L, l_stats);
    lua_setfield(L, -2, "stats");
    lua_pushcfunction(L, l_events);
    lua_setfield(L, -2, "events");
    lua_pushcfunction(L, l_correlation);
    lua_setfield(L, -2, "correlation");
    lua_pushcfunction(L, l_available);
    lua_setfield(L, -2, "available");
    lua_pushcfunction(L, l_coverage);
    lua_setfield(L, -2, "coverage");
    lua_pushcfunction(L, l_instrumentation);
    lua_setfield(L, -2, "instrumentation");
    lua_pushcfunction(L, l_processes);
    lua_setfield(L, -2, "processes");
    lua_pushcfunction(L, l_storage);
    lua_setfield(L, -2, "storage");
    lua_pushcfunction(L, l_entities);
    lua_setfield(L, -2, "entities");
    lua_pushcfunction(L, l_frame_event);
    lua_setfield(L, -2, "frame_event");
    lua_pushcfunction(L, l_region);
    lua_setfield(L, -2, "region");
}

int DiagnosticEngine::l_entities(lua_State* L) {
    auto* f = frame(L);
    lua_newtable(L);
    int i = 1;
    std::vector<std::string> seen;
    seen.reserve(32);
    auto add = [&](const std::string& e) {
        if (e.empty()) {
            return;
        }
        for (const auto& s : seen) {
            if (s == e) {
                return;
            }
        }
        seen.push_back(e);
        lua_pushstring(L, e.c_str());
        lua_rawseti(L, -2, i++);
    };
    add("cpu");
    add("gpu");
    add("memory");
    add("storage");
    add("network");
    for (const auto& d : f->snapshot->storage) {
        add(d.id);
    }
    for (const auto& n : f->snapshot->network) {
        add(n.id);
    }
    return 1;
}

void DiagnosticEngine::upsert(DiagnosticRecord rec, std::int64_t now_ns, int cooldown_seconds) {
    rec.observation = clip(std::move(rec.observation));
    rec.hypothesis = clip(std::move(rec.hypothesis));
    rec.limitations = clip(std::move(rec.limitations));
    rec.investigate = clip(std::move(rec.investigate));
    rec.title = clip(std::move(rec.title));
    rec.start_ns = now_ns;
    rec.updated_ns = now_ns;
    rec.active = true;
    rec.life = DiagnosticLife::Active;
    for (auto& existing : records_) {
        if (existing.rule_id != rec.rule_id || existing.entity != rec.entity) {
            continue;
        }
        if (!existing.active && existing.life == DiagnosticLife::Closed && cooldown_seconds > 0
            && now_ns - existing.updated_ns
                   < static_cast<std::int64_t>(cooldown_seconds) * 1'000'000'000LL) {
            return;
        }
        if (existing.active) rec.start_ns = existing.start_ns;
        existing = rec;
        existing.active = true;
        existing.life = DiagnosticLife::Active;
        return;
    }
    records_.push_back(std::move(rec));
    while (records_.size() > 48) {
        records_.erase(records_.begin());
    }
}

void DiagnosticEngine::close_missing(const std::vector<std::string>& seen,
                                     const std::vector<std::string>& ran, std::int64_t now_ns) {
    for (auto& rec : records_) {
        if (!rec.active) {
            continue;
        }
        if (std::find(ran.begin(), ran.end(), rec.rule_id) == ran.end()) {
            continue;
        }
        const auto key = rec.rule_id + "\n" + rec.entity;
        if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
            rec.active = false;
            rec.life = DiagnosticLife::Closed;
            rec.updated_ns = now_ns;
        }
    }
}

int DiagnosticEngine::l_frame_event(lua_State* L) {
    auto* f = frame(L);
    if (!f || !f->frame_ctx) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    lua_pushstring(L, f->frame_ctx->kind.c_str());
    lua_setfield(L, -2, "kind");
    lua_pushinteger(L, f->frame_ctx->window_seconds);
    lua_setfield(L, -2, "window_seconds");
    lua_pushboolean(L, f->frame_ctx->posterior_complete ? 1 : 0);
    lua_setfield(L, -2, "posterior_complete");
    return 1;
}

int DiagnosticEngine::l_region(lua_State* L) {
    auto* f = frame(L);
    const int o = self_off(L);
    const char* which = luaL_optstring(L, 1 + o, "event");
    const char* metric = luaL_optstring(L, 2 + o, nullptr);
    if (!f || !f->frame_ctx) {
        lua_pushnil(L);
        return 1;
    }
    const std::vector<FrameRegionLua>* rows = &f->frame_ctx->during;
    if (std::string_view(which) == "before") {
        rows = &f->frame_ctx->before;
    } else if (std::string_view(which) == "after") {
        rows = &f->frame_ctx->after;
    }
    lua_newtable(L);
    int i = 1;
    for (const auto& r : *rows) {
        if (metric && r.metric != metric) {
            continue;
        }
        lua_newtable(L);
        lua_pushstring(L, r.metric.c_str());
        lua_setfield(L, -2, "metric");
        lua_pushinteger(L, static_cast<lua_Integer>(r.n));
        lua_setfield(L, -2, "n");
        lua_pushnumber(L, r.median);
        lua_setfield(L, -2, "median");
        lua_pushnumber(L, r.mean);
        lua_setfield(L, -2, "mean");
        lua_pushboolean(L, r.complete ? 1 : 0);
        lua_setfield(L, -2, "complete");
        lua_rawseti(L, -2, i++);
        if (metric) {
            break;
        }
    }
    return 1;
}

bool DiagnosticEngine::run_rule(LoadedRule& rule, const core::TelemetrySnapshot& snapshot,
                                const temporal::TemporalEngine& engine, std::int64_t now_ns,
                                std::vector<std::string>& seen, const FrameLuaContext* frame_ctx) {
    auto* L = rule.lua->state();
    lua_getfield(L, LUA_REGISTRYINDEX, "perflens.rule");
    lua_getfield(L, -1, "evaluate");
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    EvalFrame eval{&snapshot, &engine, frame_ctx};
    install_ctx(L, &eval);
    if (!rule.lua->pcall(1, 1)) {
        return false;
    }
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    DiagnosticRecord rec;
    rec.rule_id = rule.meta.id;
    rec.rule_version = rule.meta.version;
    rec.category = rule.meta.category;
    rec.window_seconds = rule.meta.window_seconds;
    rec.entity = field_str(L, -1, "entity");
    if (rec.entity.empty()) {
        rec.entity = rec.category;
    }
    rec.title = field_str(L, -1, "title");
    rec.observation = field_str(L, -1, "observation");
    rec.hypothesis = field_str(L, -1, "hypothesis");
    rec.limitations = field_str(L, -1, "limitations");
    rec.investigate = field_str(L, -1, "investigate");
    lua_getfield(L, -1, "evidence");
    if (lua_istable(L, -1)) {
        const auto n = lua_rawlen(L, -1);
        for (int i = 1; i <= static_cast<int>(n) && i <= 12; ++i) {
            lua_rawgeti(L, -1, i);
            auto id = lua_str(L, -1);
            if (!id.empty()) {
                rec.evidence.push_back(std::move(id));
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 2);
    if (rec.title.empty() || rec.observation.empty()) {
        return true;
    }
    seen.push_back(rec.rule_id + "\n" + rec.entity);
    upsert(std::move(rec), now_ns, rule.meta.cooldown_seconds);
    ++stats_.produced;
    return true;
}

void DiagnosticEngine::evaluate(const core::TelemetrySnapshot& snapshot,
                                const temporal::TemporalEngine& engine) {
    const auto t0 = std::chrono::steady_clock::now();
    stats_ = {};
    ++tick_;
    const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            snapshot.monotonic_ts.time_since_epoch())
                            .count();
    std::vector<std::string> seen;
    std::vector<std::string> ran;
    const std::size_t offset = static_cast<std::size_t>(tick_ % std::max<std::size_t>(1, rules_.size()));
    for (std::size_t n = 0; n < rules_.size(); ++n) {
        auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        auto& rule = rules_[(offset + n) % rules_.size()];
        if (rule.meta.category == "frame") {
            continue;
        }
        RuleTiming timing;
        timing.id = rule.meta.id;
        timing.disabled = rule.disabled;
        if (rule.disabled) {
            ++stats_.disabled;
            stats_.rules.push_back(timing);
            continue;
        }
        if (now_ns < rule.next_due_ns) {
            stats_.rules.push_back(timing);
            continue;
        }
        if (elapsed > kBudgetMs) {
            timing.deferred = true;
            stats_.deferred = true;
            stats_.rules.push_back(timing);
            continue;
        }
        bool ready = true;
        bool reused = false;
        for (const auto& id : rule.meta.required_metrics) {
            const auto* sample = core::find_sample(snapshot, id);
            if (sample && sample->freshness == core::ObservationFreshness::Reused && sample->has_value()) {
                reused = true;
                continue;
            }
            if (!sample || !sample->ingestible() || sample->monotonic_ts > snapshot.monotonic_ts) {
                ready = false;
                break;
            }
            if (rule.meta.min_observations > 0) {
                const auto& stats = engine.live_evidence().stats;
                const auto st = std::ranges::find(stats, id, &temporal::SeriesStats::metric_id);
                if (st == stats.end() || static_cast<int>(st->n) < rule.meta.min_observations) {
                    ready = false;
                    break;
                }
            }
        }
        if (rule.meta.id == "process.contention" && ready) {
            reused |= !snapshot.processes.empty() && std::ranges::all_of(snapshot.processes,
                [](const auto& p) { return p.reused; });
            ready = reused || std::ranges::any_of(snapshot.processes, [](const auto& p) {
                return !p.reused && p.cpu_available && std::isfinite(p.cpu_percent)
                    && p.status == core::MetricStatus::Available;
            });
        }
        if (!ready) {
            for (auto& rec : records_) {
                if (rec.rule_id == rule.meta.id && rec.life == DiagnosticLife::Active) {
                    rec.life = DiagnosticLife::Inconclusive;
                    rec.active = false;
                    rec.updated_ns = now_ns;
                }
            }
            stats_.rules.push_back(timing);
            continue;
        }
        if (reused) {
            stats_.rules.push_back(timing);
            continue;
        }
        const auto start = std::chrono::steady_clock::now();
        timing.ran = true;
        if (!run_rule(rule, snapshot, engine, now_ns, seen)) {
            timing.failed = true;
            timing.error = rule.lua->last_error();
            ++rule.consecutive_failures;
            ++stats_.failed;
            if (rule.consecutive_failures >= 3) {
                rule.disabled = true;
                timing.disabled = true;
                ++stats_.disabled;
            }
        } else {
            ran.push_back(rule.meta.id);
            rule.consecutive_failures = 0;
            rule.next_due_ns = now_ns + static_cast<std::int64_t>(rule.meta.interval_seconds) * 1'000'000'000LL;
        }
        timing.duration_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        timing.instructions = rule.lua->instructions();
        timing.memory = rule.lua->memory_used();
        stats_.rules.push_back(std::move(timing));
    }
    close_missing(seen, ran, now_ns);
    stats_.total_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void DiagnosticEngine::evaluate_frame(const core::TelemetrySnapshot& snapshot,
                                      const temporal::TemporalEngine& engine,
                                      const FrameLuaContext& frame) {
    const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            snapshot.monotonic_ts.time_since_epoch())
                            .count();
    std::vector<std::string> seen;
    for (auto& rule : rules_) {
        if (rule.disabled || rule.meta.category != "frame") {
            continue;
        }
        run_rule(rule, snapshot, engine, now_ns, seen, &frame);
    }
}

} // namespace perflens::diagnostics
