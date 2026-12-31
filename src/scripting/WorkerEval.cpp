#include "WorkerEval.hpp"

#include "diagnostics/LuaRuntime.hpp"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

namespace perflens::scripting {
namespace {

int self_off(lua_State* L) {
    return lua_istable(L, 1) ? 1 : 0;
}

const IpcRequest* pack(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "perflens.pack");
    auto* p = static_cast<const IpcRequest*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return p;
}

const PackedMetric* find_metric(const IpcRequest& req, const char* id) {
    for (const auto& m : req.metrics) {
        if (m.id == id) {
            return &m;
        }
    }
    return nullptr;
}

void push_metric(lua_State* L, const PackedMetric* sample) {
    if (sample == nullptr) {
        lua_pushnil(L);
        return;
    }
    lua_newtable(L);
    lua_pushstring(L, sample->id.c_str());
    lua_setfield(L, -2, "id");
    lua_pushboolean(L, sample->available ? 1 : 0);
    lua_setfield(L, -2, "available");
    lua_pushstring(L, sample->status.c_str());
    lua_setfield(L, -2, "status");
    lua_pushstring(L, sample->freshness.c_str());
    lua_setfield(L, -2, "freshness");
    lua_pushstring(L, sample->unit.c_str());
    lua_setfield(L, -2, "unit");
    lua_pushinteger(L, sample->timestamp_ns);
    lua_setfield(L, -2, "timestamp_ns");
    lua_pushstring(L, sample->source.c_str());
    lua_setfield(L, -2, "source");
    if (!sample->entity.empty()) {
        lua_pushstring(L, sample->entity.c_str());
        lua_setfield(L, -2, "entity");
    }
    if (sample->available) {
        lua_pushnumber(L, sample->value);
    } else {
        lua_pushnil(L);
    }
    lua_setfield(L, -2, "value");
    lua_pushstring(L, sample->reason.c_str());
    lua_setfield(L, -2, "reason");
}

int l_metric(lua_State* L) {
    const auto* req = pack(L);
    const auto id = luaL_checkstring(L, 1 + self_off(L));
    push_metric(L, find_metric(*req, id));
    return 1;
}

int l_stats(lua_State* L) {
    const auto* req = pack(L);
    const auto id = luaL_checkstring(L, 1 + self_off(L));
    for (const auto& st : req->stats) {
        // Sem estatística calculada, a contagem continua disponível em coverage().
        if (st.metric_id != id || !st.sufficient) {
            continue;
        }
        lua_newtable(L);
        lua_pushinteger(L, st.n);
        lua_setfield(L, -2, "n");
        lua_pushboolean(L, st.sufficient ? 1 : 0);
        lua_setfield(L, -2, "sufficient");
        lua_pushnumber(L, st.mean);
        lua_setfield(L, -2, "mean");
        lua_pushnumber(L, st.median);
        lua_setfield(L, -2, "median");
        lua_pushnumber(L, st.ewma);
        lua_setfield(L, -2, "ewma");
        lua_pushnumber(L, st.min);
        lua_setfield(L, -2, "min");
        lua_pushnumber(L, st.max);
        lua_setfield(L, -2, "max");
        lua_pushboolean(L, st.p95_valid ? 1 : 0);
        lua_setfield(L, -2, "p95_valid");
        if (st.p95_valid) {
            lua_pushnumber(L, st.p95);
            lua_setfield(L, -2, "p95");
        }
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int l_events(lua_State* L) {
    const auto* req = pack(L);
    const char* metric = luaL_optstring(L, 1 + self_off(L), nullptr);
    lua_newtable(L);
    int i = 1;
    for (const auto& ev : req->events) {
        if (metric != nullptr && ev.metric != metric) {
            continue;
        }
        lua_newtable(L);
        lua_pushstring(L, ev.type.c_str());
        lua_setfield(L, -2, "type");
        lua_pushstring(L, ev.metric.c_str());
        lua_setfield(L, -2, "metric");
        lua_pushboolean(L, ev.active ? 1 : 0);
        lua_setfield(L, -2, "active");
        lua_pushnumber(L, ev.observed);
        lua_setfield(L, -2, "observed");
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int l_correlation(lua_State* L) {
    const auto* req = pack(L);
    const auto a = luaL_checkstring(L, 1 + self_off(L));
    const auto b = luaL_checkstring(L, 2 + self_off(L));
    for (const auto& c : req->correlations) {
        if (c.metric_a != a || c.metric_b != b) {
            continue;
        }
        lua_newtable(L);
        lua_pushboolean(L, c.valid ? 1 : 0);
        lua_setfield(L, -2, "valid");
        if (c.valid) {
            lua_pushnumber(L, c.pearson);
            lua_setfield(L, -2, "pearson");
            lua_pushnumber(L, c.spearman);
            lua_setfield(L, -2, "spearman");
            if (c.lag_steps) {
                lua_pushinteger(L, c.lag_steps);
                lua_setfield(L, -2, "lag");
            }
        }
        lua_pushinteger(L, c.pairs);
        lua_setfield(L, -2, "pairs");
        lua_pushinteger(L, c.window_seconds);
        lua_setfield(L, -2, "window_seconds");
        lua_pushstring(L, c.reason.c_str());
        lua_setfield(L, -2, "reason");
        lua_pushstring(L, c.limitation.c_str());
        lua_setfield(L, -2, "limitation");
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int l_available(lua_State* L) {
    const auto* req = pack(L);
    const auto* m = find_metric(*req, luaL_checkstring(L, 1 + self_off(L)));
    lua_pushboolean(L, m && m->available ? 1 : 0);
    return 1;
}

int l_coverage(lua_State* L) {
    const auto* req = pack(L);
    const auto id = luaL_checkstring(L, 1 + self_off(L));
    lua_newtable(L);
    for (const auto& st : req->stats) {
        if (st.metric_id == id) {
            lua_pushinteger(L, st.n);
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

void set_context(lua_State* L, const IpcRequest& req) {
    lua_pushstring(L, req.source.c_str());
    lua_setfield(L, -2, "source");
    lua_pushstring(L, req.origin.c_str());
    lua_setfield(L, -2, "data_origin");
    if (!req.session.empty()) {
        lua_pushstring(L, req.session.c_str());
        lua_setfield(L, -2, "session");
    }
    lua_pushinteger(L, req.as_of_ns);
    lua_setfield(L, -2, "as_of_ns");
}

int l_instrumentation(lua_State* L) {
    lua_newtable(L);
    set_context(L, *pack(L));
    lua_pushstring(L, "worker");
    lua_setfield(L, -2, "origin");
    return 1;
}

void set_measure(lua_State* L, const char* field, const std::optional<double>& value) {
    if (value && std::isfinite(*value) && *value >= 0) {
        lua_pushnumber(L, *value);
        lua_setfield(L, -2, field);
    }
}

int l_processes(lua_State* L) {
    const auto* req = pack(L);
    lua_newtable(L);
    int i = 1;
    for (const auto& p : req->processes) {
        lua_newtable(L);
        lua_pushinteger(L, p.pid);
        lua_setfield(L, -2, "pid");
        lua_pushstring(L, p.name.c_str());
        lua_setfield(L, -2, "name");
        lua_pushboolean(L, p.cpu && std::isfinite(*p.cpu) && *p.cpu >= 0);
        lua_setfield(L, -2, "cpu_available");
        set_measure(L, "cpu", p.cpu);
        set_measure(L, "memory", p.memory);
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int l_storage(lua_State* L) {
    const auto* req = pack(L);
    lua_newtable(L);
    int i = 1;
    for (const auto& d : req->storage) {
        lua_newtable(L);
        lua_pushstring(L, d.id.c_str());
        lua_setfield(L, -2, "id");
        set_measure(L, "read_iops", d.read_iops);
        set_measure(L, "write_iops", d.write_iops);
        set_measure(L, "queue_depth", d.queue_depth);
        set_measure(L, "busy_percent", d.busy_percent);
        set_measure(L, "busy_percent_raw", d.busy_percent_raw);
        set_measure(L, "read_latency_ms", d.read_latency_ms);
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int l_entities(lua_State* L) {
    const auto* req = pack(L);
    lua_newtable(L);
    int i = 1;
    // O histórico conserva os IDs das métricas, mas não a entidade de cada amostra.
    for (std::string_view id : {"cpu", "gpu", "memory"}) {
        if (std::any_of(req->metrics.begin(), req->metrics.end(), [&](const auto& metric) {
                return metric.entity == id || (metric.id.starts_with(id) && metric.id.size() > id.size()
                                                && metric.id[id.size()] == '.');
            })) {
            lua_pushlstring(L, id.data(), id.size());
            lua_rawseti(L, -2, i++);
        }
    }
    for (const auto& d : req->storage) {
        lua_pushstring(L, d.id.c_str());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

std::string field_str(lua_State* L, int table, const char* key) {
    lua_getfield(L, table, key);
    std::size_t len = 0;
    const char* s = lua_tolstring(L, -1, &len);
    std::string out = s ? std::string(s, std::min(len, std::size_t{2048})) : std::string{};
    lua_pop(L, 1);
    return out;
}

int error_line(const std::string& err) {
    const auto colon = err.find(':');
    if (colon == std::string::npos) {
        return 0;
    }
    const auto next = err.find(':', colon + 1);
    if (next == std::string::npos) {
        return 0;
    }
    try {
        return std::stoi(err.substr(colon + 1, next - colon - 1));
    } catch (...) {
        return 0;
    }
}

void collect_diag(lua_State* L, IpcResponse& res, const std::string& script_id) {
    PackedDiag d;
    d.title = field_str(L, -1, "title");
    d.observation = field_str(L, -1, "observation");
    d.hypothesis = field_str(L, -1, "hypothesis");
    d.limitations = field_str(L, -1, "limitations");
    d.entity = field_str(L, -1, "entity");
    d.state = "hypothesis";
    if (d.limitations.find("causal") == std::string::npos) {
        if (!d.limitations.empty()) {
            d.limitations += " ";
        }
        d.limitations += "Hipótese; não é causalidade comprovada. Script " + script_id + ".";
    }
    lua_getfield(L, -1, "evidence");
    if (lua_istable(L, -1)) {
        const auto n = lua_rawlen(L, -1);
        for (int i = 1; i <= static_cast<int>(n) && i <= 12; ++i) {
            lua_rawgeti(L, -1, i);
            std::size_t len = 0;
            const char* s = lua_tolstring(L, -1, &len);
            if (s) {
                d.evidence.emplace_back(s, len);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    if (!d.title.empty() && !d.observation.empty() && res.diagnostics.size() < kMaxDiagnosticsOut) {
        res.diagnostics.push_back(std::move(d));
    }
}

void collect_metric(lua_State* L, IpcResponse& res, std::int64_t ts) {
    PackedDerived m;
    m.id = field_str(L, -1, "id");
    m.name = field_str(L, -1, "name");
    m.unit = field_str(L, -1, "unit");
    m.entity = field_str(L, -1, "entity");
    m.availability = field_str(L, -1, "availability");
    lua_getfield(L, -1, "value");
    const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
    if (numeric) m.value = lua_tonumber(L, -1);
    lua_pop(L, 1);
    if (!numeric || !std::isfinite(m.value)
        || (!m.availability.empty() && m.availability != "available" && m.availability != "derived")) {
        if (res.warnings.size() < kMaxMetricsOut)
            res.warnings.emplace_back("Métrica ignorada: valor indisponível ou inválido.");
        return;
    }
    m.timestamp_ns = ts;
    if (m.availability.empty()) {
        m.availability = "available";
    }
    if (res.metrics.size() < kMaxMetricsOut) {
        res.metrics.push_back(std::move(m));
    }
}

} // namespace

IpcResponse evaluate_isolated(const IpcRequest& req) {
    IpcResponse res;
    res.id = req.id;
    res.version = kProtocolVersion;
    const auto t0 = std::chrono::steady_clock::now();
    diagnostics::LuaRuntime lua;
    if (!lua.valid()) {
        res.error = lua.last_error();
        return res;
    }
    if (!lua.load_source(req.script_id.empty() ? "custom" : req.script_id, req.code)) {
        res.error = lua.last_error();
        res.line = error_line(res.error);
        res.lua_bytes = lua.memory_used();
        res.instructions = lua.instructions();
        res.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }
    if (req.op == "validate") {
        res.ok = true;
        res.lua_bytes = lua.memory_used();
        res.instructions = lua.instructions();
        res.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }
    auto* L = lua.state();
    lua_pushlightuserdata(L, const_cast<IpcRequest*>(&req));
    lua_setfield(L, LUA_REGISTRYINDEX, "perflens.pack");
    if (!lua_istable(L, -1)) {
        res.error = "o script deve devolver uma tabela com evaluate";
        return res;
    }
    lua_getfield(L, -1, "evaluate");
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 2);
        res.error = "evaluate ausente";
        return res;
    }
    lua_newtable(L);
    set_context(L, req);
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
    if (!lua.pcall(1, 1)) {
        res.error = lua.last_error();
        res.line = error_line(res.error);
        res.lua_bytes = lua.memory_used();
        res.instructions = lua.instructions();
        res.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }
    if (lua_isnil(L, -1)) {
        res.ok = true;
    } else if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "title");
        const bool single = lua_isstring(L, -1);
        lua_pop(L, 1);
        if (single) {
            collect_diag(L, res, req.script_id);
        }
        lua_getfield(L, -1, "diagnostics");
        if (lua_istable(L, -1)) {
            const auto n = lua_rawlen(L, -1);
            for (int i = 1; i <= static_cast<int>(n); ++i) {
                lua_rawgeti(L, -1, i);
                if (lua_istable(L, -1)) {
                    collect_diag(L, res, req.script_id);
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
        lua_getfield(L, -1, "metrics");
        if (lua_istable(L, -1)) {
            const auto n = lua_rawlen(L, -1);
            for (int i = 1; i <= static_cast<int>(n); ++i) {
                lua_rawgeti(L, -1, i);
                if (lua_istable(L, -1)) {
                    collect_metric(L, res, req.as_of_ns);
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
        lua_getfield(L, -1, "id");
        const bool has_id = lua_isstring(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "value");
        const bool has_value = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (has_id && has_value) collect_metric(L, res, req.as_of_ns);
        res.ok = true;
    } else {
        res.error = "resultado Lua inválido";
    }
    res.lua_bytes = lua.memory_used();
    res.instructions = lua.instructions();
    res.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return res;
}

} // namespace perflens::scripting
