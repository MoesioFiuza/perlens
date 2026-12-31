#include "Library.hpp"
#include "apps/AppId.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <sstream>

namespace perflens::sessions {
namespace {

bool terminal(const std::string& state) {
    return state == "completed" || state == "interrupted" || state == "failed";
}

bool mostly_numeric(const std::string& v) {
    return !v.empty() && std::all_of(v.begin(), v.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || c == '.' || c == ' ';
    });
}

void put(std::string& out, std::string_view key, const std::string& value) {
    out.append(key);
    out.push_back('=');
    for (char c : value) {
        out.push_back(c == '\n' ? ' ' : c);
    }
    out.push_back('\n');
}

// Independente do locale do processo: a interface Qt activa o locale do
// utilizador e printf passaria a escrever vírgula decimal.
std::string num(double v) {
    char buf[40];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, 9);
    return r.ec == std::errc{} ? std::string(buf, r.ptr) : std::string("0");
}

std::optional<double> to_double(const std::string& v) {
    double d = 0;
    const auto r = std::from_chars(v.data(), v.data() + v.size(), d);
    if (r.ec != std::errc{} || r.ptr != v.data() + v.size()) {
        return std::nullopt;
    }
    return d;
}

std::optional<std::int64_t> to_int(const std::string& v) {
    std::int64_t d = 0;
    const auto r = std::from_chars(v.data(), v.data() + v.size(), d);
    if (r.ec != std::errc{} || r.ptr != v.data() + v.size()) {
        return std::nullopt;
    }
    return d;
}

} // namespace

std::string fallback_app_name(const std::string& app_id) {
    if (app_id.starts_with("steam:")) {
        return "Aplicação Steam " + app_id.substr(6);
    }
    if (app_id.starts_with("epic:")) {
        return "Aplicação Epic";
    }
    return "Aplicação nativa";
}

EffectiveApplications effective_applications(const LibraryEntry& entry, const AppNameResolver& resolve) {
    EffectiveApplications out;
    out.state = entry.meta(kAssocKey);
    if (!entry.applications.empty() || !out.state.empty()) {
        out.apps = entry.applications;
        return out;
    }
    // Ainda não avaliada: vale o que o launcher declarou, sem inferências.
    std::vector<std::string> declared;
    for (const auto& p : entry.producers) {
        if (!p.declared_app.empty() && std::ranges::find(declared, p.declared_app) == declared.end()) {
            declared.push_back(p.declared_app);
        }
    }
    for (const auto& id : declared) {
        SessionApplication a;
        a.app_id = id;
        a.app_name = resolve ? resolve(id) : std::string{};
        if (a.app_name.empty()) {
            a.app_name = fallback_app_name(id);
        }
        // Uma só aplicação declarada é a principal. Várias: nenhuma é escolhida.
        a.role = declared.size() == 1 ? "primary" : "secondary";
        a.source = "launcher";
        out.apps.push_back(std::move(a));
    }
    out.derived = !out.apps.empty();
    return out;
}

LibraryGroup group_of(const LibraryEntry& entry, const EffectiveApplications& apps) {
    LibraryGroup g;
    for (const auto& a : apps.apps) {
        if (a.role == "primary") {
            g.kind = GroupKind::Application;
            g.app_id = a.app_id;
            g.name = a.app_name;
            return g;
        }
    }
    if (apps.apps.size() >= 2) {
        g.kind = GroupKind::Multiple;
        return g;
    }
    if (apps.apps.size() == 1) {
        g.kind = GroupKind::Application;
        g.app_id = apps.apps.front().app_id;
        g.name = apps.apps.front().app_name;
        return g;
    }
    // Sem frames e sem decisão do utilizador: gravação de sistema.
    g.kind = entry.queues.empty() && apps.state.empty() ? GroupKind::System : GroupKind::Unassociated;
    return g;
}

bool materialize_association(SessionStore& store, const LibraryEntry& entry, const AppNameResolver& resolve,
                             std::string& error) {
    if (!terminal(entry.summary.state) || !store.library_ready() || !store.exclusive()) {
        return false;
    }
    const auto eff = effective_applications(entry, resolve);
    if (!eff.derived) {
        return false;
    }
    return store.associate(entry.summary.id, eff.apps, false, kAssocAuto, error);
}

std::vector<EnvironmentField> library_environment(const LibraryEntry& entry) {
    const auto fields = flat_json_fields(entry.environment_json);
    auto get = [&](std::string_view key) -> std::string {
        for (const auto& [k, v] : fields) {
            if (k == key) {
                return v;
            }
        }
        return {};
    };
    auto trimmed = [](std::string v) {
        while (!v.empty() && v.back() == ' ') {
            v.pop_back();
        }
        while (!v.empty() && v.front() == ' ') {
            v.erase(v.begin());
        }
        return v;
    };
    std::string cpu;
    std::string gpu;
    std::string driver;
    for (const auto& [k, v] : fields) {
        if (k.starts_with("device.cpu.") && cpu.empty()) {
            cpu = trimmed(v);
        }
        if (k.starts_with("device.gpu.") && gpu.empty()) {
            // Formato gravado: "<fabricante> <nome> <driver>"; driver vazio deixa espaço final.
            if (!v.empty() && v.back() != ' ') {
                const auto sp = v.rfind(' ');
                if (sp != std::string::npos) {
                    driver = v.substr(sp + 1);
                    gpu = trimmed(v.substr(0, sp));
                }
            }
            if (gpu.empty()) {
                gpu = trimmed(v);
            }
        }
    }
    // Versões antigas gravaram o marcador numérico em vez do texto.
    auto label = [&](std::string_view key) {
        auto v = get(key);
        return mostly_numeric(v) ? std::string{} : v;
    };
    std::string version = entry.summary.perflens_version.empty() ? get("perflens") : entry.summary.perflens_version;
    return {
        {"os", get("distribution")},
        {"kernel", get("kernel")},
        {"cpu", cpu},
        {"gpu", gpu},
        {"driver", driver},
        {"mesa", get("mesa")},
        {"proton", get("proton")},
        {"profile", get("collection.profile")},
        {"gamemode", get("gamemode")},
        {"tuned", get("tuned_profile")},
        {"governor", label("governor")},
        {"epp", label("epp")},
        {"perflens", version},
        {"protocol", get("capture.protocol")},
    };
}

std::string queue_identity(const FrameQueueRef& q) {
    std::ostringstream o;
    o << q.pid << '/' << q.process_start << '/' << q.instance << '/' << q.device << '/' << q.queue;
    return o.str();
}

std::optional<FrameQueueRef> summary_queue(const LibraryEntry& entry) {
    if (entry.queues.empty()) {
        return std::nullopt;
    }
    if (entry.queues.size() == 1) {
        return entry.queues.front();
    }
    const auto chosen = entry.meta("summary.stream");
    for (const auto& q : entry.queues) {
        if (!chosen.empty() && queue_identity(q) == chosen) {
            return q;
        }
    }
    return std::nullopt;
}

std::string encode_summary(const PerformanceSummary& s) {
    std::string out;
    put(out, "status", s.status);
    put(out, "reason", s.reason);
    put(out, "stream", s.stream);
    put(out, "streams", std::to_string(s.streams));
    put(out, "frames", std::to_string(s.frames));
    put(out, "gaps", std::to_string(s.gaps));
    put(out, "losses", std::to_string(s.losses));
    put(out, "observed_ns", std::to_string(s.observed_ns));
    auto opt = [&](std::string_view k, const std::optional<double>& v) {
        if (v) {
            put(out, k, num(*v));
        }
    };
    opt("fps", s.fps);
    opt("low1", s.low1);
    opt("low01", s.low01);
    opt("p95_ms", s.p95_ms);
    opt("p99_ms", s.p99_ms);
    opt("p999_ms", s.p999_ms);
    opt("events_per_min", s.events_per_min);
    opt("coverage", s.coverage);
    for (const auto& [k, v] : s.hardware) {
        put(out, "hw." + k, num(v));
    }
    return out;
}

std::optional<PerformanceSummary> decode_summary(const std::string& payload) {
    PerformanceSummary s;
    bool status = false;
    bool valid = true;
    // Um número ilegível invalida o registo inteiro: o resumo é recalculado.
    const auto real = [&](const std::string& text) {
        const auto v = to_double(text);
        valid = valid && v.has_value();
        return v;
    };
    std::size_t i = 0;
    while (i < payload.size()) {
        auto nl = payload.find('\n', i);
        if (nl == std::string::npos) {
            nl = payload.size();
        }
        const auto line = payload.substr(i, nl - i);
        i = nl + 1;
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const auto key = line.substr(0, eq);
        const auto value = line.substr(eq + 1);
        auto integer = [&](std::int64_t& field) {
            if (auto v = to_int(value)) {
                field = *v;
            } else {
                valid = false;
            }
        };
        if (key == "status") {
            s.status = value;
            status = true;
        } else if (key == "reason") {
            s.reason = value;
        } else if (key == "stream") {
            s.stream = value;
        } else if (key == "streams") {
            s.streams = static_cast<int>(to_int(value).value_or(0));
        } else if (key == "frames") {
            integer(s.frames);
        } else if (key == "gaps") {
            integer(s.gaps);
        } else if (key == "losses") {
            integer(s.losses);
        } else if (key == "observed_ns") {
            integer(s.observed_ns);
        } else if (key == "fps") {
            s.fps = real(value);
        } else if (key == "low1") {
            s.low1 = real(value);
        } else if (key == "low01") {
            s.low01 = real(value);
        } else if (key == "p95_ms") {
            s.p95_ms = real(value);
        } else if (key == "p99_ms") {
            s.p99_ms = real(value);
        } else if (key == "p999_ms") {
            s.p999_ms = real(value);
        } else if (key == "events_per_min") {
            s.events_per_min = real(value);
        } else if (key == "coverage") {
            s.coverage = real(value);
        } else if (key.starts_with("hw.")) {
            if (auto v = real(value)) {
                s.hardware.emplace_back(key.substr(3), *v);
            }
        }
    }
    if (!status || !valid) {
        return std::nullopt;
    }
    return s;
}

PerformanceSummary summarize_session(SessionStore& store, sqlite3* db, const LibraryEntry& entry,
                                     const std::atomic<bool>* cancel) {
    PerformanceSummary out;
    out.streams = static_cast<int>(entry.queues.size());
    const auto queue = summary_queue(entry);
    if (!entry.queues.empty() && !queue) {
        out.status = "needs_stream";
        out.reason = "Sessão com vários streams. Escolha o stream a resumir.";
        return out;
    }
    const bool done = entry.summary.state == "completed";
    SummaryKey key;
    key.session_id = entry.summary.id;
    key.queue_id = queue ? queue->id : 0;
    key.method = kSummaryMethod;

    // Revisão da fonte. Sessões concluídas são imutáveis por contrato: o
    // escritor só acrescenta frames à sessão activa. O último id e a contagem
    // da fila confirmam-no sem reler os frames.
    std::int64_t last_id = 0;
    std::int64_t count = entry.summary.sample_count;
    if (queue) {
        std::string error;
        SqliteStmt st;
        if (!st.prepare(db, "SELECT COUNT(*),COALESCE(MAX(id),0) FROM frame_calls WHERE stream_id=?", error)) {
            out.reason = error;
            return out;
        }
        st.bind_int64(1, queue->id);
        if (st.step() == SQLITE_ROW) {
            count = st.column_int64(0);
            last_id = st.column_int64(1);
        }
    }
    if (done) {
        if (const auto hit = store.cached_summary(key);
            hit && hit->source_last_id == last_id && hit->source_frames == count) {
            if (auto s = decode_summary(hit->payload)) {
                s->queue_id = key.queue_id;
                s->method = key.method;
                s->cached = true;
                return *s;
            }
        }
    }

    FrameReplayScope scope;
    FrameScanOptions options;
    options.cancel = cancel;
    options.keep_intervals = 2'000'000;
    options.telemetry_only = !queue;
    options.keep_distribution = false;
    if (queue) {
        scope.pid = queue->pid;
        scope.process_start = queue->process_start;
        scope.instance = queue->instance;
        scope.device = queue->device;
        scope.queue = queue->queue;
        out.queue_id = queue->id;
        out.stream = queue_identity(*queue);
    }
    std::string error;
    const auto side = load_frame_side(store, db, entry.summary, scope, 0, 0, 0, error, options);
    if (side.cancelled || (cancel && cancel->load(std::memory_order_relaxed))) {
        out.status = "cancelled";
        return out;
    }
    if (!error.empty()) {
        out.reason = error;
        return out;
    }
    for (const auto& [id, st] : side.hardware) {
        if (st.time_weighted) out.hardware.emplace_back(id + ".mean", st.time_weighted_mean);
        out.hardware.emplace_back(id + ".max", st.max);
    }
    out.frames = side.presentations;
    out.gaps = side.gaps;
    out.losses = side.losses;
    out.observed_ns = side.observed_ns;
    const auto& f = side.frametime;
    if (!queue) {
        out.reason = "Sessão sem frames.";
    } else if (side.swapchains > 1 && f.n == 0) {
        out.status = "limited";
        out.reason = "Sem intervalos contínuos no mesmo alvo.";
    } else if (f.n == 0) {
        out.reason = "Sem intervalos válidos entre apresentações.";
    } else {
        out.fps = f.fps;
        out.low1 = f.low1;
        out.low01 = f.low01;
        out.p95_ms = f.p95;
        out.p99_ms = f.p99;
        out.p999_ms = f.p999;
        out.events_per_min = side.events_per_min;
        if (entry.summary.duration_ns > 0) {
            out.coverage = std::min(1.0, static_cast<double>(side.observed_ns)
                                             / static_cast<double>(entry.summary.duration_ns));
        }
        if (!done) {
            out.status = "partial";
            out.reason = entry.summary.state == "interrupted" ? "Sessão interrompida: resumo do que foi gravado."
                                                              : "Sessão em curso: resumo provisório.";
        } else if (side.truncated) {
            out.status = "limited";
            out.reason = "Limitado às primeiras 2 000 000 apresentações.";
        } else if (side.swapchains > 1) {
            out.status = "limited";
            out.reason = "A fila usou vários alvos. Trocas de alvo foram excluídas.";
        } else {
            out.status = "exact";
        }
    }
    if (done && store.exclusive()) {
        SummaryRecord rec;
        rec.key = key;
        rec.source_last_id = last_id;
        rec.source_frames = count;
        rec.status = out.status;
        rec.payload = encode_summary(out);
        std::string ignored;
        (void)store.store_summary(rec, ignored);
    }
    return out;
}

} // namespace perflens::sessions
