#include "Protocol.hpp"

#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>

#include <cstring>
#include <locale>
#include <sstream>

namespace perflens::scripting {
namespace {

void append_str(std::ostringstream& o, bool& first, std::string_view k, std::string_view v) {
    if (!first) {
        o << ',';
    }
    first = false;
    o << '"' << json_escape(k) << "\":\"" << json_escape(v) << '"';
}

void append_num(std::ostringstream& o, bool& first, std::string_view k, double v) {
    if (!first) {
        o << ',';
    }
    first = false;
    o << '"' << json_escape(k) << "\":" << v;
}

void append_bool(std::ostringstream& o, bool& first, std::string_view k, bool v) {
    if (!first) {
        o << ',';
    }
    first = false;
    o << '"' << json_escape(k) << "\":" << (v ? "true" : "false");
}

bool write_all(int fd, const void* data, std::size_t n) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    std::size_t off = 0;
    while (off < n) {
        const ssize_t w = ::write(fd, p + off, n - off);
        if (w <= 0) {
            return false;
        }
        off += static_cast<std::size_t>(w);
    }
    return true;
}

bool read_all(int fd, void* data, std::size_t n, int timeout_ms, bool* timed_out) {
    auto* p = static_cast<std::uint8_t*>(data);
    std::size_t off = 0;
    while (off < n) {
        pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int rc = ::poll(&pfd, 1, timeout_ms);
        if (rc == 0) {
            if (timed_out) {
                *timed_out = true;
            }
            return false;
        }
        if (rc < 0) {
            return false;
        }
        const ssize_t r = ::read(fd, p + off, n - off);
        if (r <= 0) {
            return false;
        }
        off += static_cast<std::size_t>(r);
    }
    return true;
}

PackedMetric metric_from(const Json& j) {
    PackedMetric m;
    m.id = j.str("id");
    m.unit = j.str("unit");
    m.status = j.str("status");
    m.freshness = j.str("freshness");
    m.reason = j.str("reason");
    m.entity = j.str("entity");
    m.available = j.boolean("available");
    m.value = j.num("value");
    return m;
}

} // namespace

std::string encode_request(const IpcRequest& req) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << '{';
    bool first = true;
    append_num(o, first, "v", req.version);
    append_str(o, first, "id", req.id);
    append_str(o, first, "op", req.op);
    append_str(o, first, "script_id", req.script_id);
    append_str(o, first, "source", req.source);
    append_str(o, first, "code", req.code);
    append_num(o, first, "as_of_ns", static_cast<double>(req.as_of_ns));
    o << ",\"metrics\":[";
    bool mf = true;
    for (const auto& m : req.metrics) {
        if (m.id.size() > 128) {
            continue;
        }
        if (!mf) {
            o << ',';
        }
        mf = false;
        bool f = true;
        o << '{';
        append_str(o, f, "id", m.id);
        append_str(o, f, "unit", m.unit);
        append_str(o, f, "status", m.status);
        append_str(o, f, "freshness", m.freshness);
        append_str(o, f, "reason", m.reason);
        append_str(o, f, "entity", m.entity);
        append_bool(o, f, "available", m.available);
        append_num(o, f, "value", m.value);
        o << '}';
    }
    o << "],\"stats\":[";
    bool sf = true;
    for (const auto& s : req.stats) {
        if (!sf) {
            o << ',';
        }
        sf = false;
        bool f = true;
        o << '{';
        append_str(o, f, "metric_id", s.metric_id);
        append_num(o, f, "n", s.n);
        append_bool(o, f, "sufficient", s.sufficient);
        append_num(o, f, "mean", s.mean);
        append_num(o, f, "median", s.median);
        append_num(o, f, "ewma", s.ewma);
        append_num(o, f, "min", s.min);
        append_num(o, f, "max", s.max);
        append_bool(o, f, "p95_valid", s.p95_valid);
        append_num(o, f, "p95", s.p95);
        o << '}';
    }
    o << "],\"events\":[";
    bool ef = true;
    for (const auto& e : req.events) {
        if (!ef) {
            o << ',';
        }
        ef = false;
        bool f = true;
        o << '{';
        append_str(o, f, "type", e.type);
        append_str(o, f, "metric", e.metric);
        append_bool(o, f, "active", e.active);
        append_num(o, f, "observed", e.observed);
        o << '}';
    }
    o << "],\"storage\":[";
    bool df = true;
    for (const auto& d : req.storage) {
        if (!df) {
            o << ',';
        }
        df = false;
        bool f = true;
        o << '{';
        append_str(o, f, "id", d.id);
        append_num(o, f, "read_iops", d.read_iops);
        append_num(o, f, "write_iops", d.write_iops);
        append_num(o, f, "queue_depth", d.queue_depth);
        append_num(o, f, "busy_percent", d.busy_percent);
        append_num(o, f, "busy_percent_raw", d.busy_percent_raw);
        append_num(o, f, "read_latency_ms", d.read_latency_ms);
        o << '}';
    }
    o << "],\"processes\":[";
    bool pf = true;
    for (const auto& p : req.processes) {
        if (!pf) {
            o << ',';
        }
        pf = false;
        bool f = true;
        o << '{';
        append_num(o, f, "pid", p.pid);
        append_str(o, f, "name", p.name);
        append_num(o, f, "cpu", p.cpu);
        append_num(o, f, "memory", p.memory);
        o << '}';
    }
    o << "],\"correlations\":[";
    bool cf = true;
    int ncorr = 0;
    for (const auto& c : req.correlations) {
        if (ncorr >= kMaxCorrelations) {
            break;
        }
        ++ncorr;
        if (!cf) {
            o << ',';
        }
        cf = false;
        bool f = true;
        o << '{';
        append_str(o, f, "a", c.metric_a);
        append_str(o, f, "b", c.metric_b);
        append_num(o, f, "pearson", c.pearson);
        append_num(o, f, "spearman", c.spearman);
        append_num(o, f, "lag", c.lag_steps);
        append_num(o, f, "pairs", c.pairs);
        append_num(o, f, "window_seconds", c.window_seconds);
        append_bool(o, f, "valid", c.valid);
        append_str(o, f, "reason", c.reason);
        append_str(o, f, "limitation", c.limitation);
        o << '}';
    }
    o << "]}";
    return o.str();
}

std::string encode_response(const IpcResponse& res) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << '{';
    bool first = true;
    append_num(o, first, "v", res.version);
    append_str(o, first, "id", res.id);
    append_bool(o, first, "ok", res.ok);
    append_str(o, first, "error", res.error);
    append_num(o, first, "line", res.line);
    append_num(o, first, "ms", res.ms);
    append_num(o, first, "lua_bytes", static_cast<double>(res.lua_bytes));
    append_num(o, first, "instructions", res.instructions);
    append_bool(o, first, "timeout", res.timeout);
    append_bool(o, first, "isolated", res.isolated);
    o << ",\"warnings\":[";
    bool wf = true;
    for (const auto& w : res.warnings) {
        if (!wf) {
            o << ',';
        }
        wf = false;
        o << '"' << json_escape(w) << '"';
    }
    o << "],\"diagnostics\":[";
    bool dfirst = true;
    for (const auto& d : res.diagnostics) {
        if (!dfirst) {
            o << ',';
        }
        dfirst = false;
        bool f = true;
        o << '{';
        append_str(o, f, "title", d.title);
        append_str(o, f, "observation", d.observation);
        append_str(o, f, "hypothesis", d.hypothesis);
        append_str(o, f, "limitations", d.limitations);
        append_str(o, f, "entity", d.entity);
        append_str(o, f, "state", d.state);
        o << ",\"evidence\":[";
        bool ef = true;
        for (const auto& e : d.evidence) {
            if (!ef) {
                o << ',';
            }
            ef = false;
            o << '"' << json_escape(e) << '"';
        }
        o << "]}";
    }
    o << "],\"metrics\":[";
    bool mfirst = true;
    for (const auto& m : res.metrics) {
        if (!mfirst) {
            o << ',';
        }
        mfirst = false;
        bool f = true;
        o << '{';
        append_str(o, f, "id", m.id);
        append_str(o, f, "name", m.name);
        append_str(o, f, "unit", m.unit);
        append_str(o, f, "entity", m.entity);
        append_num(o, f, "value", m.value);
        append_num(o, f, "timestamp_ns", static_cast<double>(m.timestamp_ns));
        append_str(o, f, "availability", m.availability);
        o << '}';
    }
    o << "]}";
    return o.str();
}

std::optional<IpcRequest> decode_request(std::string_view payload) {
    Json root;
    auto view = payload;
    if (!json_parse(view, root) || root.type != Json::Type::Object) {
        return std::nullopt;
    }
    IpcRequest req;
    req.version = static_cast<int>(root.num("v"));
    if (req.version != kProtocolVersion) {
        return std::nullopt;
    }
    req.id = root.str("id");
    req.op = root.str("op");
    req.script_id = root.str("script_id");
    req.source = root.str("source");
    req.code = root.str("code");
    req.as_of_ns = root.i64("as_of_ns");
    if (const auto* m = root.get("metrics"); m && m->type == Json::Type::Array) {
        for (const auto& item : m->a) {
            if (req.metrics.size() >= kMaxEvidenceMetrics) {
                break;
            }
            req.metrics.push_back(metric_from(item));
        }
    }
    if (const auto* s = root.get("stats"); s && s->type == Json::Type::Array) {
        for (const auto& item : s->a) {
            PackedStat st;
            st.metric_id = item.str("metric_id");
            st.n = static_cast<int>(item.num("n"));
            st.sufficient = item.boolean("sufficient");
            st.mean = item.num("mean");
            st.median = item.num("median");
            st.ewma = item.num("ewma");
            st.min = item.num("min");
            st.max = item.num("max");
            st.p95_valid = item.boolean("p95_valid");
            st.p95 = item.num("p95");
            req.stats.push_back(std::move(st));
            if (req.stats.size() >= 64) {
                break;
            }
        }
    }
    if (const auto* e = root.get("events"); e && e->type == Json::Type::Array) {
        for (const auto& item : e->a) {
            PackedEvent ev;
            ev.type = item.str("type");
            ev.metric = item.str("metric");
            ev.active = item.boolean("active");
            ev.observed = item.num("observed");
            req.events.push_back(std::move(ev));
            if (req.events.size() >= 24) {
                break;
            }
        }
    }
    if (const auto* d = root.get("storage"); d && d->type == Json::Type::Array) {
        for (const auto& item : d->a) {
            PackedStorage s;
            s.id = item.str("id");
            s.read_iops = item.num("read_iops");
            s.write_iops = item.num("write_iops");
            s.queue_depth = item.num("queue_depth");
            s.busy_percent = item.num("busy_percent");
            s.busy_percent_raw = item.num("busy_percent_raw");
            s.read_latency_ms = item.num("read_latency_ms");
            req.storage.push_back(std::move(s));
            if (req.storage.size() >= 8) {
                break;
            }
        }
    }
    if (const auto* p = root.get("processes"); p && p->type == Json::Type::Array) {
        for (const auto& item : p->a) {
            PackedProcess pr;
            pr.pid = static_cast<std::int32_t>(item.num("pid"));
            pr.name = item.str("name");
            pr.cpu = item.num("cpu");
            pr.memory = item.num("memory");
            req.processes.push_back(std::move(pr));
            if (req.processes.size() >= 8) {
                break;
            }
        }
    }
    if (const auto* c = root.get("correlations"); c && c->type == Json::Type::Array) {
        for (const auto& item : c->a) {
            PackedCorrelation row;
            row.metric_a = item.str("a");
            row.metric_b = item.str("b");
            row.pearson = item.num("pearson");
            row.spearman = item.num("spearman");
            row.lag_steps = static_cast<int>(item.num("lag"));
            row.pairs = static_cast<int>(item.num("pairs"));
            row.window_seconds = static_cast<int>(item.num("window_seconds"));
            row.valid = item.boolean("valid");
            row.reason = item.str("reason");
            row.limitation = item.str("limitation");
            req.correlations.push_back(std::move(row));
            if (req.correlations.size() >= kMaxCorrelations) {
                break;
            }
        }
    }
    if (req.op != "validate" && req.op != "eval") {
        return std::nullopt;
    }
    if (req.code.size() > 128 * 1024) {
        return std::nullopt;
    }
    return req;
}

std::optional<IpcResponse> decode_response(std::string_view payload) {
    Json root;
    auto view = payload;
    if (!json_parse(view, root) || root.type != Json::Type::Object) {
        return std::nullopt;
    }
    IpcResponse res;
    res.version = static_cast<int>(root.num("v"));
    res.id = root.str("id");
    res.ok = root.boolean("ok");
    res.error = root.str("error");
    res.line = static_cast<int>(root.num("line"));
    res.ms = root.num("ms");
    res.lua_bytes = static_cast<std::size_t>(root.num("lua_bytes"));
    res.instructions = static_cast<int>(root.num("instructions"));
    res.timeout = root.boolean("timeout");
    res.isolated = root.boolean("isolated", true);
    if (const auto* w = root.get("warnings"); w && w->type == Json::Type::Array) {
        for (const auto& item : w->a) {
            if (item.type == Json::Type::String) {
                res.warnings.push_back(item.s);
            }
        }
    }
    if (const auto* d = root.get("diagnostics"); d && d->type == Json::Type::Array) {
        for (const auto& item : d->a) {
            PackedDiag diag;
            diag.title = item.str("title");
            diag.observation = item.str("observation");
            diag.hypothesis = item.str("hypothesis");
            diag.limitations = item.str("limitations");
            diag.entity = item.str("entity");
            diag.state = item.str("state");
            if (const auto* ev = item.get("evidence"); ev && ev->type == Json::Type::Array) {
                for (const auto& e : ev->a) {
                    if (e.type == Json::Type::String) {
                        diag.evidence.push_back(e.s);
                    }
                }
            }
            res.diagnostics.push_back(std::move(diag));
        }
    }
    if (const auto* m = root.get("metrics"); m && m->type == Json::Type::Array) {
        for (const auto& item : m->a) {
            PackedDerived met;
            met.id = item.str("id");
            met.name = item.str("name");
            met.unit = item.str("unit");
            met.entity = item.str("entity");
            met.value = item.num("value");
            met.timestamp_ns = item.i64("timestamp_ns");
            met.availability = item.str("availability");
            res.metrics.push_back(std::move(met));
        }
    }
    return res;
}

bool write_frame(int fd, std::string_view payload) {
    if (payload.size() > kMaxMessageBytes) {
        return false;
    }
    const std::uint32_t magic = kIpcMagic;
    const std::uint32_t size = static_cast<std::uint32_t>(payload.size());
    return write_all(fd, &magic, 4) && write_all(fd, &size, 4) && write_all(fd, payload.data(), payload.size());
}

std::optional<std::string> read_frame(int fd, int timeout_ms, bool* timed_out) {
    if (timed_out) {
        *timed_out = false;
    }
    std::uint32_t magic = 0;
    std::uint32_t size = 0;
    if (!read_all(fd, &magic, 4, timeout_ms, timed_out) || magic != kIpcMagic) {
        return std::nullopt;
    }
    if (!read_all(fd, &size, 4, timeout_ms, timed_out) || size == 0 || size > kMaxMessageBytes) {
        return std::nullopt;
    }
    std::string payload(size, '\0');
    if (!read_all(fd, payload.data(), size, timeout_ms, timed_out)) {
        return std::nullopt;
    }
    return payload;
}

} // namespace perflens::scripting
