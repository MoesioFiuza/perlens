#include "Protocol.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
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
    if (!std::isfinite(v)) {
        return;
    }
    if (!first) {
        o << ',';
    }
    first = false;
    o << '"' << json_escape(k) << "\":" << v;
}

void append_num(std::ostringstream& o, bool& first, std::string_view k, std::optional<double> v) {
    if (v) append_num(o, first, k, *v);
}

std::optional<double> number(const Json& obj, std::string_view key) {
    const auto* v = obj.get(key);
    if (!v || v->type != Json::Type::Number || !std::isfinite(v->n)) return std::nullopt;
    return v->n;
}

// JsonMini armazena números em double. Preserve os inteiros longos além de 53 bits.
constexpr std::int64_t kSafeInteger = (std::int64_t{1} << 53) - 1;

void append_ns(std::ostringstream& o, bool& first, std::string_view key, std::int64_t ns) {
    if (ns >= -kSafeInteger && ns <= kSafeInteger) {
        append_num(o, first, key, static_cast<double>(ns));
    } else {
        append_str(o, first, key, std::to_string(ns));
    }
}

std::int64_t read_ns(const Json& obj, std::string_view key) {
    if (auto n = number(obj, key); n && std::abs(*n) <= kSafeInteger && std::trunc(*n) == *n)
        return static_cast<std::int64_t>(*n);
    const auto text = obj.str(key);
    std::int64_t ns{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, ns);
    return parsed.ec == std::errc{} && parsed.ptr == end ? ns : 0;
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
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) {
            return false;
        }
        off += static_cast<std::size_t>(w);
    }
    return true;
}

bool ready(int fd, short events, IpcDeadline deadline, std::stop_token stop, bool* timed_out) {
    using namespace std::chrono;
    while (!stop.stop_requested()) {
        int wait = -1;
        if (deadline != IpcDeadline::max()) {
            const auto left = ceil<milliseconds>(deadline - steady_clock::now()).count();
            if (left <= 0) {
                if (timed_out) *timed_out = true;
                return false;
            }
            wait = static_cast<int>(std::min<std::int64_t>(left, std::numeric_limits<int>::max()));
        }
        if (stop.stop_possible() && (wait < 0 || wait > 10)) wait = 10;
        pollfd pfd{fd, events, 0};
        const int rc = ::poll(&pfd, 1, wait);
        if (rc == 0 || (rc < 0 && errno == EINTR)) continue;
        if (rc < 0 || !(pfd.revents & events)) return false;
        if (steady_clock::now() >= deadline) {
            if (timed_out) *timed_out = true;
            return false;
        }
        return !stop.stop_requested();
    }
    return false;
}

bool read_all(int fd, void* data, std::size_t n, IpcDeadline deadline, std::stop_token stop, bool* timed_out) {
    auto* p = static_cast<std::uint8_t*>(data);
    std::size_t off = 0;
    while (off < n) {
        if (!ready(fd, POLLIN, deadline, stop, timed_out)) return false;
        const ssize_t r = ::read(fd, p + off, n - off);
        if (r < 0 && (errno == EINTR || errno == EAGAIN)) continue;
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
    const auto v = number(j, "value");
    m.available = j.boolean("available") && v.has_value();
    if (m.available) m.value = *v;
    m.timestamp_ns = read_ns(j, "timestamp_ns");
    m.source = j.str("source");
    return m;
}

} // namespace

std::string encode_request(const IpcRequest& req) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(std::numeric_limits<double>::max_digits10);
    o << '{';
    bool first = true;
    append_num(o, first, "v", req.version);
    append_str(o, first, "id", req.id);
    append_str(o, first, "op", req.op);
    append_str(o, first, "script_id", req.script_id);
    append_str(o, first, "source", req.source);
    append_str(o, first, "origin", req.origin);
    append_str(o, first, "session", req.session);
    append_str(o, first, "code", req.code);
    append_ns(o, first, "as_of_ns", req.as_of_ns);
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
        append_str(o, f, "source", m.source);
        append_ns(o, f, "timestamp_ns", m.timestamp_ns);
        append_bool(o, f, "available", m.available);
        if (m.available) append_num(o, f, "value", m.value);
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
    o << std::setprecision(std::numeric_limits<double>::max_digits10);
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
        append_ns(o, f, "timestamp_ns", m.timestamp_ns);
        append_str(o, f, "availability", m.availability);
        o << '}';
    }
    o << "]}";
    return o.str();
}

std::optional<IpcRequest> decode_request(std::string_view payload) {
    Json root;
    if (!json_document(payload, root) || root.type != Json::Type::Object) {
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
    req.origin = root.str("origin");
    req.session = root.str("session");
    req.code = root.str("code");
    req.as_of_ns = read_ns(root, "as_of_ns");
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
            st.sufficient = item.boolean("sufficient") && number(item, "mean") && number(item, "median")
                && number(item, "ewma") && number(item, "min") && number(item, "max");
            st.mean = item.num("mean");
            st.median = item.num("median");
            st.ewma = item.num("ewma");
            st.min = item.num("min");
            st.max = item.num("max");
            st.p95_valid = st.sufficient && item.boolean("p95_valid") && number(item, "p95");
            st.p95 = item.num("p95");
            req.stats.push_back(std::move(st));
            if (req.stats.size() >= kMaxEvidenceMetrics) {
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
            const auto observed = number(item, "observed");
            if (!observed) continue;
            ev.observed = *observed;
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
            s.read_iops = number(item, "read_iops");
            s.write_iops = number(item, "write_iops");
            s.queue_depth = number(item, "queue_depth");
            s.busy_percent = number(item, "busy_percent");
            s.busy_percent_raw = number(item, "busy_percent_raw");
            s.read_latency_ms = number(item, "read_latency_ms");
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
            pr.cpu = number(item, "cpu");
            pr.memory = number(item, "memory");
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
            row.valid = item.boolean("valid") && number(item, "pearson") && number(item, "spearman");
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
    if (!json_document(payload, root) || root.type != Json::Type::Object || root.num("v") != kProtocolVersion) {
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
    res.isolated = root.boolean("isolated", false);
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
            const auto value = number(item, "value");
            if (!value) continue;
            met.value = *value;
            met.timestamp_ns = read_ns(item, "timestamp_ns");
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
    const auto deadline = timeout_ms < 0 ? IpcDeadline::max()
        : std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    return read_frame_until(fd, deadline, {}, timed_out);
}

bool send_frame_until(int socket, std::string_view payload, IpcDeadline deadline,
                      std::stop_token stop, bool* timed_out) {
    if (timed_out) *timed_out = false;
    if (payload.empty() || payload.size() > kMaxMessageBytes) return false;
    const std::uint32_t header[]{kIpcMagic, static_cast<std::uint32_t>(payload.size())};
    for (auto part : {std::string_view(reinterpret_cast<const char*>(header), sizeof(header)), payload}) {
        while (!part.empty()) {
            if (!ready(socket, POLLOUT, deadline, stop, timed_out)) return false;
            const auto n = ::send(socket, part.data(), part.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (n <= 0) return false;
            part.remove_prefix(static_cast<std::size_t>(n));
        }
    }
    return true;
}

std::optional<std::string> read_frame_until(int fd, IpcDeadline deadline, std::stop_token stop, bool* timed_out) {
    if (timed_out) {
        *timed_out = false;
    }
    std::uint32_t magic = 0;
    std::uint32_t size = 0;
    if (!read_all(fd, &magic, 4, deadline, stop, timed_out) || magic != kIpcMagic) {
        return std::nullopt;
    }
    if (!read_all(fd, &size, 4, deadline, stop, timed_out) || size == 0 || size > kMaxMessageBytes) {
        return std::nullopt;
    }
    std::string payload(size, '\0');
    if (!read_all(fd, payload.data(), size, deadline, stop, timed_out)) {
        return std::nullopt;
    }
    return payload;
}

} // namespace perflens::scripting
