// Session Library: associações, metadados editáveis e cache de resumos.
// Nada aqui altera frames, amostras ou o ambiente capturado.
#include "Database.hpp"

#include <algorithm>
#include <bit>
#include <ctime>
#include <unordered_map>

namespace perflens::sessions {
namespace {

bool application_id(std::string_view id) {
    if (id.size() > 80) {
        return false;
    }
    const bool steam = id.starts_with("steam:") && id.size() > 6;
    const bool native = id.starts_with("native:") && id.size() > 7;
    return (steam || native)
        && std::all_of(id.begin(), id.end(), [](unsigned char c) { return c > 32 && c < 127; });
}

bool known_state(std::string_view s) {
    return s == kAssocAuto || s == kAssocManual || s == kAssocRejected || s == kAssocNone;
}

bool printable(std::string_view v) {
    return std::none_of(v.begin(), v.end(), [](unsigned char c) { return c < 32 && c != '\n' && c != '\t'; });
}

constexpr std::string_view kDeclaredFields[] = {
    "scenario", "output_res", "internal_res", "preset", "api",  "upscaler",  "quality", "optiscaler",
    "optiscaler_ver", "fg",    "fg_mul",      "rt",     "vsync", "fps_limit", "game",    "proton"};

bool upsert_metadata(sqlite3* db, const std::string& id, std::string_view key, std::string_view value,
                     std::string& error) {
    SqliteStmt st;
    if (value.empty()) {
        if (!st.prepare(db, "DELETE FROM session_metadata WHERE session_id=? AND key=?", error)) {
            return false;
        }
        st.bind_text(1, id);
        st.bind_text(2, key);
    } else {
        if (!st.prepare(db,
                        "INSERT INTO session_metadata(session_id,key,value,updated_unix) VALUES(?,?,?,?) "
                        "ON CONFLICT(session_id,key) DO UPDATE SET value=excluded.value,"
                        "updated_unix=excluded.updated_unix",
                        error)) {
            return false;
        }
        st.bind_text(1, id);
        st.bind_text(2, key);
        st.bind_text(3, value);
        st.bind_int64(4, static_cast<std::int64_t>(std::time(nullptr)));
    }
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(db);
        return false;
    }
    return true;
}

} // namespace

std::size_t SessionStore::metadata_limit(std::string_view key) noexcept {
    if (key == "notes" || key == "declared.notes") {
        return 2000;
    }
    if (key == "tags") {
        return 300;
    }
    if (key == kAssocKey) {
        return 16;
    }
    if (key == "summary.stream") {
        return 120;
    }
    if (key.starts_with("declared.")) {
        key.remove_prefix(9);
        return std::ranges::find(kDeclaredFields, key) != std::end(kDeclaredFields) ? 120 : 0;
    }
    return 0;
}

std::vector<LibraryEntry> SessionStore::library() const {
    std::vector<LibraryEntry> out;
    for (auto& row : list()) {
        LibraryEntry e;
        e.summary = std::move(row);
        out.push_back(std::move(e));
    }
    if (out.empty()) {
        return out;
    }
    std::unordered_map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < out.size(); ++i) {
        index.emplace(out[i].summary.id, i);
    }
    std::lock_guard lock(query_mutex_);
    if (!read_.valid()) {
        return out;
    }
    std::string error;
    auto each = [&](const char* sql, auto&& take) {
        SqliteStmt st;
        if (!st.prepare(read_.get(), sql, error)) {
            return;
        }
        while (st.step() == SQLITE_ROW) {
            const auto it = index.find(st.column_text(0));
            if (it != index.end()) {
                take(out[it->second], st);
            }
        }
    };
    each("SELECT session_id,id,pid,process_start,instance,device,queue FROM frame_queues ORDER BY id",
         [](LibraryEntry& e, SqliteStmt& st) {
             FrameQueueRef q;
             q.id = st.column_int64(1);
             q.pid = static_cast<std::uint32_t>(st.column_int64(2));
             q.process_start = std::bit_cast<std::uint64_t>(st.column_int64(3));
             q.instance = std::bit_cast<std::uint64_t>(st.column_int64(4));
             q.device = std::bit_cast<std::uint64_t>(st.column_int64(5));
             q.queue = std::bit_cast<std::uint64_t>(st.column_int64(6));
             e.queues.push_back(q);
         });
    each("SELECT session_id,json FROM session_environment",
         [](LibraryEntry& e, SqliteStmt& st) { e.environment_json = st.column_text(1); });
    if (!library_ready_) {
        return out;
    }
    each("SELECT session_id,app_id,app_name,role,source,updated_unix FROM session_applications "
         "ORDER BY session_id, role='primary' DESC, app_name",
         [](LibraryEntry& e, SqliteStmt& st) {
             e.applications.push_back({st.column_text(1), st.column_text(2), st.column_text(3),
                                       st.column_text(4), st.column_int64(5)});
         });
    each("SELECT session_id,pid,process_start,comm,declared_app FROM session_producers "
         "ORDER BY session_id,pid,process_start",
         [](LibraryEntry& e, SqliteStmt& st) {
             ProducerRecord p;
             p.pid = static_cast<std::uint32_t>(st.column_int64(1));
             p.process_start = std::bit_cast<std::uint64_t>(st.column_int64(2));
             p.comm = st.column_null(3) ? std::string{} : st.column_text(3);
             p.declared_app = st.column_null(4) ? std::string{} : st.column_text(4);
             e.producers.push_back(std::move(p));
         });
    each("SELECT session_id,key,value FROM session_metadata ORDER BY session_id,key",
         [](LibraryEntry& e, SqliteStmt& st) { e.metadata.emplace_back(st.column_text(1), st.column_text(2)); });
    return out;
}

std::optional<LibraryEntry> SessionStore::library_entry(const std::string& id) const {
    for (auto& e : library()) {
        if (e.summary.id == id) {
            return std::move(e);
        }
    }
    return std::nullopt;
}

std::vector<std::pair<std::string, std::string>> SessionStore::session_metadata(const std::string& id) const {
    std::vector<std::pair<std::string, std::string>> out;
    std::lock_guard lock(query_mutex_);
    if (!read_.valid() || !library_ready_) {
        return out;
    }
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(), "SELECT key,value FROM session_metadata WHERE session_id=? ORDER BY key", error)) {
        return out;
    }
    st.bind_text(1, id);
    while (st.step() == SQLITE_ROW) {
        out.emplace_back(st.column_text(0), st.column_text(1));
    }
    return out;
}

bool SessionStore::associate(const std::string& id, const std::vector<SessionApplication>& apps, bool replace,
                             std::string_view state, std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_ || !library_ready_) {
        error = "sem escritor exclusivo";
        return false;
    }
    int primaries = 0;
    for (const auto& a : apps) {
        if (!application_id(a.app_id) || a.app_name.empty() || a.app_name.size() > 200 || !printable(a.app_name)
            || (a.role != "primary" && a.role != "secondary") || (a.source != "launcher" && a.source != "manual")) {
            error = "associação inválida";
            return false;
        }
        primaries += a.role == "primary";
    }
    if (primaries > 1 || (!state.empty() && !known_state(state))) {
        error = "associação inválida";
        return false;
    }
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    SqliteStmt st;
    if (replace) {
        if (!st.prepare(write_.get(), "DELETE FROM session_applications WHERE session_id=?", error)) {
            return false;
        }
        st.bind_text(1, id);
        if (st.step() != SQLITE_DONE) {
            error = sqlite3_errmsg(write_.get());
            return false;
        }
        st.finalize();
    }
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    for (const auto& a : apps) {
        if (a.role == "primary") {
            // A principal anterior é rebaixada antes: o índice único nunca é violado.
            if (!st.prepare(write_.get(),
                            "UPDATE session_applications SET role='secondary',updated_unix=? "
                            "WHERE session_id=? AND role='primary' AND app_id<>?",
                            error)) {
                return false;
            }
            st.bind_int64(1, now);
            st.bind_text(2, id);
            st.bind_text(3, a.app_id);
            if (st.step() != SQLITE_DONE) {
                error = sqlite3_errmsg(write_.get());
                return false;
            }
            st.finalize();
        }
        if (!st.prepare(write_.get(),
                        "INSERT INTO session_applications(session_id,app_id,app_name,role,source,updated_unix) "
                        "VALUES(?,?,?,?,?,?) ON CONFLICT(session_id,app_id) DO UPDATE SET "
                        "app_name=excluded.app_name,role=excluded.role,source=excluded.source,"
                        "updated_unix=excluded.updated_unix",
                        error)) {
            return false;
        }
        st.bind_text(1, id);
        st.bind_text(2, a.app_id);
        st.bind_text(3, a.app_name);
        st.bind_text(4, a.role);
        st.bind_text(5, a.source);
        st.bind_int64(6, now);
        if (st.step() != SQLITE_DONE) {
            error = sqlite3_errmsg(write_.get());
            return false;
        }
        st.finalize();
    }
    if (!state.empty() && !upsert_metadata(write_.get(), id, kAssocKey, state, error)) {
        return false;
    }
    return txn.commit();
}

bool SessionStore::promote_application(const std::string& id, const std::string& app_id, std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_ || !library_ready_) {
        error = "sem escritor exclusivo";
        return false;
    }
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    for (const char* sql : {"UPDATE session_applications SET role='secondary',updated_unix=?1 "
                            "WHERE session_id=?2 AND role='primary' AND app_id<>?3",
                            "UPDATE session_applications SET role='primary',updated_unix=?1 "
                            "WHERE session_id=?2 AND app_id=?3"}) {
        SqliteStmt st;
        if (!st.prepare(write_.get(), sql, error)) {
            return false;
        }
        st.bind_int64(1, now);
        st.bind_text(2, id);
        st.bind_text(3, app_id);
        if (st.step() != SQLITE_DONE) {
            error = sqlite3_errmsg(write_.get());
            return false;
        }
    }
    if (sqlite3_changes(write_.get()) != 1) {
        error = "aplicação não associada a esta sessão";
        return false;
    }
    if (!upsert_metadata(write_.get(), id, kAssocKey, kAssocManual, error)) {
        return false;
    }
    return txn.commit();
}

bool SessionStore::dissociate(const std::string& id, const std::string& app_id, std::string_view state,
                              std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_ || !library_ready_) {
        error = "sem escritor exclusivo";
        return false;
    }
    if (!state.empty() && !known_state(state)) {
        error = "estado inválido";
        return false;
    }
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    app_id.empty() ? "DELETE FROM session_applications WHERE session_id=?1"
                                   : "DELETE FROM session_applications WHERE session_id=?1 AND app_id=?2",
                    error)) {
        return false;
    }
    st.bind_text(1, id);
    if (!app_id.empty()) {
        st.bind_text(2, app_id);
    }
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        return false;
    }
    st.finalize();
    if (!state.empty() && !upsert_metadata(write_.get(), id, kAssocKey, state, error)) {
        return false;
    }
    return txn.commit();
}

bool SessionStore::set_metadata(const std::string& id,
                                const std::vector<std::pair<std::string, std::string>>& fields,
                                std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_ || !library_ready_) {
        error = "sem escritor exclusivo";
        return false;
    }
    for (const auto& [key, value] : fields) {
        const auto limit = metadata_limit(key);
        if (!limit) {
            error = "chave de metadado desconhecida: " + key;
            return false;
        }
        if (value.size() > limit || !printable(value)) {
            error = "valor recusado em " + key;
            return false;
        }
        if (key == kAssocKey && !value.empty() && !known_state(value)) {
            error = "estado inválido";
            return false;
        }
    }
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    for (const auto& [key, value] : fields) {
        if (!upsert_metadata(write_.get(), id, key, value, error)) {
            return false;
        }
    }
    return txn.commit();
}

std::optional<SummaryRecord> SessionStore::cached_summary(const SummaryKey& key) const {
    std::lock_guard lock(query_mutex_);
    if (!read_.valid() || !library_ready_) {
        return std::nullopt;
    }
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(),
                    "SELECT source_last_id,source_frames,status,payload,computed_unix FROM session_summaries "
                    "WHERE session_id=? AND queue_id=? AND swapchain=? AND t0_ns=? AND t1_ns=? AND method=?",
                    error)) {
        return std::nullopt;
    }
    st.bind_text(1, key.session_id);
    st.bind_int64(2, key.queue_id);
    st.bind_int64(3, std::bit_cast<std::int64_t>(key.swapchain));
    st.bind_int64(4, key.t0_ns);
    st.bind_int64(5, key.t1_ns);
    st.bind_text(6, key.method);
    if (st.step() != SQLITE_ROW) {
        return std::nullopt;
    }
    SummaryRecord r;
    r.key = key;
    r.source_last_id = st.column_int64(0);
    r.source_frames = st.column_int64(1);
    r.status = st.column_text(2);
    r.payload = st.column_text(3);
    r.computed_unix = st.column_int64(4);
    return r;
}

bool SessionStore::store_summary(const SummaryRecord& r, std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_ || !library_ready_) {
        error = "sem escritor exclusivo";
        return false;
    }
    if (r.key.method.empty() || r.key.method.size() > 64 || r.status.empty() || r.payload.size() > 16384) {
        error = "resumo recusado";
        return false;
    }
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    "INSERT INTO session_summaries(session_id,queue_id,swapchain,t0_ns,t1_ns,method,"
                    "source_last_id,source_frames,status,payload,computed_unix) VALUES(?,?,?,?,?,?,?,?,?,?,?) "
                    "ON CONFLICT(session_id,queue_id,swapchain,t0_ns,t1_ns,method) DO UPDATE SET "
                    "source_last_id=excluded.source_last_id,source_frames=excluded.source_frames,"
                    "status=excluded.status,payload=excluded.payload,computed_unix=excluded.computed_unix",
                    error)) {
        return false;
    }
    st.bind_text(1, r.key.session_id);
    st.bind_int64(2, r.key.queue_id);
    st.bind_int64(3, std::bit_cast<std::int64_t>(r.key.swapchain));
    st.bind_int64(4, r.key.t0_ns);
    st.bind_int64(5, r.key.t1_ns);
    st.bind_text(6, r.key.method);
    st.bind_int64(7, r.source_last_id);
    st.bind_int64(8, r.source_frames);
    st.bind_text(9, r.status);
    st.bind_text(10, r.payload);
    st.bind_int64(11, r.computed_unix ? r.computed_unix : static_cast<std::int64_t>(std::time(nullptr)));
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        return false;
    }
    st.finalize();
    // Cache limitado por sessão e fila: os mais antigos saem.
    if (!st.prepare(write_.get(),
                    "DELETE FROM session_summaries WHERE session_id=?1 AND queue_id=?2 "
                    "AND (swapchain,t0_ns,t1_ns,method) NOT IN (SELECT swapchain,t0_ns,t1_ns,method "
                    "FROM session_summaries WHERE session_id=?1 AND queue_id=?2 "
                    "ORDER BY computed_unix DESC, t0_ns, t1_ns LIMIT ?3)",
                    error)) {
        return false;
    }
    st.bind_text(1, r.key.session_id);
    st.bind_int64(2, r.key.queue_id);
    st.bind_int64(3, kSummaryCachePerQueue);
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        return false;
    }
    st.finalize();
    return txn.commit();
}

} // namespace perflens::sessions
