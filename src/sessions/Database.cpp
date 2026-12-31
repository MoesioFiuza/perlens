#include "Database.hpp"

#include "core/Version.hpp"
#include "VisualBucket.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <cstring>
#include <limits>
#include <map>
#include <sys/statvfs.h>
#include <unistd.h>

namespace perflens::sessions {
namespace {

static_assert(sizeof(frames::Target) == 16 && offsetof(frames::Target, image) == 8
              && offsetof(frames::Target, result) == 12);

frames::Target storage_target(frames::Target t) {
    if constexpr (std::endian::native == std::endian::big)
        return {std::byteswap(t.swapchain), std::byteswap(t.image), std::byteswap(t.result)};
    return t;
}

std::int64_t self_starttime() {
    std::ifstream in("/proc/self/stat");
    std::string line;
    if (!std::getline(in, line)) {
        return 0;
    }
    const auto rparen = line.rfind(')');
    if (rparen == std::string::npos) {
        return 0;
    }
    std::istringstream rest(line.substr(rparen + 1));
    std::string tok;
    // fields 3..21 then starttime (22)
    for (int i = 3; i < 22; ++i) {
        rest >> tok;
    }
    std::int64_t st = 0;
    rest >> st;
    return st;
}

std::uint64_t file_size(const std::string& path) {
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) {
        return 0;
    }
    return static_cast<std::uint64_t>(st.st_size);
}

constexpr const char* kSchema = R"SQL(
PRAGMA foreign_keys=ON;
CREATE TABLE IF NOT EXISTS schema_metadata (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS writer_lease (
  id INTEGER PRIMARY KEY CHECK (id = 1),
  pid INTEGER NOT NULL,
  starttime INTEGER NOT NULL,
  heartbeat_unix INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS sessions (
  id TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  description TEXT NOT NULL DEFAULT '',
  origin TEXT NOT NULL,
  state TEXT NOT NULL,
  started_unix INTEGER NOT NULL,
  ended_unix INTEGER,
  duration_ns INTEGER,
  perflens_version TEXT NOT NULL,
  schema_version INTEGER NOT NULL,
  lua_rules_version TEXT,
  interval_ms INTEGER,
  sample_count INTEGER DEFAULT 0,
  dropped_samples INTEGER DEFAULT 0,
  coverage_ratio REAL DEFAULT 1,
  limitations TEXT,
  bytes_logical INTEGER DEFAULT 0,
  interrupt_reason TEXT,
  last_sample_ns INTEGER,
  hardware_summary TEXT,
  created_unix INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS session_environment (
  session_id TEXT PRIMARY KEY REFERENCES sessions(id) ON DELETE CASCADE,
  json TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS session_metrics (
  id INTEGER PRIMARY KEY,
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  metric_id TEXT NOT NULL,
  unit TEXT,
  UNIQUE(session_id, metric_id)
);
CREATE TABLE IF NOT EXISTS metric_samples (
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  metric_row INTEGER NOT NULL REFERENCES session_metrics(id),
  rel_ns INTEGER NOT NULL,
  value REAL,
  status TEXT NOT NULL,
  freshness TEXT NOT NULL,
  reason TEXT,
  PRIMARY KEY (session_id, metric_row, rel_ns)
) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS session_events (
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  event_id TEXT NOT NULL,
  type TEXT,
  metric TEXT,
  entity TEXT,
  start_ns INTEGER,
  end_ns INTEGER,
  active INTEGER,
  observed REAL,
  evidence TEXT,
  PRIMARY KEY (session_id, event_id)
);
CREATE TABLE IF NOT EXISTS session_diagnostics (
  id INTEGER PRIMARY KEY,
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  rule_id TEXT NOT NULL,
  rule_version INTEGER,
  entity TEXT NOT NULL,
  title TEXT,
  category TEXT,
  observation TEXT,
  hypothesis TEXT,
  limitations TEXT,
  investigate TEXT,
  life TEXT,
  start_ns INTEGER,
  updated_ns INTEGER,
  window_seconds INTEGER,
  UNIQUE(session_id, rule_id, entity)
);
CREATE TABLE IF NOT EXISTS diagnostic_evidence (
  diagnostic_id INTEGER NOT NULL REFERENCES session_diagnostics(id) ON DELETE CASCADE,
  metric_id TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS session_markers (
  id INTEGER PRIMARY KEY,
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  kind TEXT NOT NULL,
  title TEXT NOT NULL,
  description TEXT,
  rel_ns INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS session_collection_stats (
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  rel_ns INTEGER NOT NULL,
  collect_ms REAL,
  engine_ms REAL,
  lua_ms REAL,
  dropped INTEGER,
  PRIMARY KEY (session_id, rel_ns)
);
CREATE INDEX IF NOT EXISTS idx_sessions_origin ON sessions(origin, started_unix);
CREATE TABLE IF NOT EXISTS frame_origins(
    session_id TEXT PRIMARY KEY REFERENCES sessions(id) ON DELETE CASCADE,
    monotonic_origin_ns INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS frame_queues(
    id INTEGER PRIMARY KEY,
    session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
    pid INTEGER NOT NULL, process_start INTEGER NOT NULL,
    instance INTEGER NOT NULL, device INTEGER NOT NULL, queue INTEGER NOT NULL,
    UNIQUE(session_id,pid,process_start,instance,device,queue)
);
CREATE TABLE IF NOT EXISTS frame_calls(
    id INTEGER PRIMARY KEY,
    session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
    stream_id INTEGER NOT NULL REFERENCES frame_queues(id) ON DELETE CASCADE,
    epoch INTEGER NOT NULL,
    seq INTEGER NOT NULL, entry INTEGER NOT NULL, duration INTEGER NOT NULL,
    delay INTEGER NOT NULL, dropped INTEGER NOT NULL, result INTEGER NOT NULL,
    flags INTEGER NOT NULL, targets BLOB NOT NULL CHECK(length(targets) BETWEEN 16 AND 128
                                                       AND length(targets)%16=0)
);
CREATE INDEX IF NOT EXISTS idx_frame_session ON frame_calls(session_id,id);
CREATE INDEX IF NOT EXISTS idx_frame_stream ON frame_calls(stream_id,id);
)SQL";

// Schema 4: só tabelas novas. CREATE TABLE simples, sem IF NOT EXISTS: uma
// estrutura pré-existente ou incompatível faz a transação falhar e reverter.
constexpr const char* kSchemaV4 = R"SQL(
CREATE TABLE session_producers(
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  pid INTEGER NOT NULL,
  process_start INTEGER NOT NULL,
  comm TEXT,
  declared_app TEXT,
  PRIMARY KEY(session_id, pid, process_start)
) WITHOUT ROWID;
CREATE TABLE session_applications(
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  app_id TEXT NOT NULL CHECK(length(app_id) BETWEEN 1 AND 80),
  app_name TEXT NOT NULL CHECK(length(app_name) <= 200),
  role TEXT NOT NULL CHECK(role IN ('primary','secondary')),
  source TEXT NOT NULL CHECK(source IN ('launcher','manual')),
  updated_unix INTEGER NOT NULL,
  PRIMARY KEY(session_id, app_id)
) WITHOUT ROWID;
CREATE UNIQUE INDEX idx_session_primary ON session_applications(session_id) WHERE role='primary';
CREATE INDEX idx_application_sessions ON session_applications(app_id, session_id);
CREATE TABLE session_metadata(
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  key TEXT NOT NULL CHECK(length(key) BETWEEN 1 AND 64),
  value TEXT NOT NULL CHECK(length(value) BETWEEN 1 AND 4096),
  updated_unix INTEGER NOT NULL,
  PRIMARY KEY(session_id, key)
) WITHOUT ROWID;
CREATE TABLE session_summaries(
  session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
  queue_id INTEGER NOT NULL,
  swapchain INTEGER NOT NULL,
  t0_ns INTEGER NOT NULL,
  t1_ns INTEGER NOT NULL,
  method TEXT NOT NULL,
  source_last_id INTEGER NOT NULL,
  source_frames INTEGER NOT NULL,
  status TEXT NOT NULL,
  payload TEXT NOT NULL CHECK(length(payload) <= 16384),
  computed_unix INTEGER NOT NULL,
  PRIMARY KEY(session_id, queue_id, swapchain, t0_ns, t1_ns, method)
) WITHOUT ROWID;
)SQL";

struct TableShape {
    const char* name;
    const char* columns; // nomes separados por vírgula, na ordem declarada
};
constexpr TableShape kLibraryTables[] = {
    {"session_producers", "session_id,pid,process_start,comm,declared_app"},
    {"session_applications", "session_id,app_id,app_name,role,source,updated_unix"},
    {"session_metadata", "session_id,key,value,updated_unix"},
    {"session_summaries",
     "session_id,queue_id,swapchain,t0_ns,t1_ns,method,source_last_id,source_frames,status,payload,computed_unix"},
};
constexpr const char* kLibraryIndexes[] = {"idx_session_primary", "idx_application_sessions"};

} // namespace

SessionStore::~SessionStore() { close(); }

void SessionStore::apply_pragmas(sqlite3* db) {
    sqlite3_exec(db, "PRAGMA foreign_keys=ON;", nullptr, nullptr, nullptr);
    sqlite3_exec(db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db, "PRAGMA wal_autocheckpoint=0;", nullptr, nullptr, nullptr);
    sqlite3_exec(db, "PRAGMA busy_timeout=3000;", nullptr, nullptr, nullptr);
    sqlite3_exec(db, "PRAGMA temp_store=MEMORY;", nullptr, nullptr, nullptr);
    sqlite3_exec(db, "PRAGMA journal_size_limit=16777216;", nullptr, nullptr, nullptr);
}

bool SessionStore::open(const DataPaths& paths, bool want_exclusive, std::string& error,
                        bool allow_migration) {
    std::lock_guard write_guard(write_mutex_);
    close();
    paths_ = paths;
    constexpr int rflags = SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX;
    if (!want_exclusive) {
        std::lock_guard query_guard(query_mutex_);
        if (!read_.open(paths_.db, rflags, error)) return false;
        sqlite3_busy_timeout(read_.get(), 3000);
        bool has_sessions = false;
        stored_schema_ = read_schema_version(read_.get(), has_sessions);
        std::string shape;
        library_ready_ = stored_schema_ == kSchemaVersion && verify_library_schema(read_.get(), shape);
        return true;
    }
    if (!ensure_dir(paths_.root, error)) {
        return false;
    }
    lock_fd_ = ::open(paths_.lock.c_str(), O_RDWR | O_CREAT, 0600);
    if (lock_fd_ < 0) {
        error = "falha ao criar arquivo de exclusão";
        return false;
    }
    exclusive_ = false;
    if (want_exclusive) {
        if (flock(lock_fd_, LOCK_EX | LOCK_NB) == 0) {
            exclusive_ = true;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            error = "outra instância detém o arquivo de exclusão";
        } else {
            error = std::string("falha ao obter exclusão: ") + std::strerror(errno);
        }
    }
    if (!exclusive_) { close(); return false; }
    const int wflags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX;
    if (!write_.open(paths_.db, wflags, error)) {
        close();
        return false;
    }
    apply_pragmas(write_.get());
    {
        // Sem chaves estrangeiras activas, excluir uma sessão deixaria órfãos.
        SqliteStmt fk;
        if (!fk.prepare(write_.get(), "PRAGMA foreign_keys", error) || fk.step() != SQLITE_ROW
            || fk.column_int64(0) != 1) {
            error = "chaves estrangeiras indisponíveis nesta conexão";
            close();
            return false;
        }
    }
    if (!migrate(error, allow_migration) || !acquire_lease(error)) {
        close();
        return false;
    }
    leased_ = true;
    if (!read_.open(paths_.db, rflags, error)) {
        close();
        return false;
    }
    sqlite3_busy_timeout(read_.get(), 3000);
    ::fchmod(lock_fd_, 0600);
    chmod(paths_.db.c_str(), 0600);
    if (!prepare_writers(error)) {
        close();
        return false;
    }
    return true;
}

void SessionStore::close() {
    std::scoped_lock guard(write_mutex_, query_mutex_);
    finalize_writers();
    if (leased_) {
        release_lease();
        sqlite3_exec(write_.get(), "PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr);
    }
    leased_ = false;
    write_.close();
    read_.close();
    if (lock_fd_ >= 0) {
        if (exclusive_) {
            flock(lock_fd_, LOCK_UN);
        }
        ::close(lock_fd_);
        lock_fd_ = -1;
    }
    exclusive_ = false;
    library_ready_ = false;
    metric_cache_.clear();
}

int SessionStore::read_schema_version(sqlite3* db, bool& has_sessions) const {
    std::string error;
    SqliteStmt st;
    has_sessions = false;
    bool has_meta = false;
    if (st.prepare(db, "SELECT name FROM sqlite_master WHERE type='table' AND name IN ('schema_metadata','sessions')",
                   error)) {
        while (st.step() == SQLITE_ROW) {
            const auto name = st.column_text(0);
            has_meta |= name == "schema_metadata";
            has_sessions |= name == "sessions";
        }
    }
    st.finalize();
    if (!has_meta
        || !st.prepare(db, "SELECT value FROM schema_metadata WHERE key='schema_version'", error)
        || st.step() != SQLITE_ROW) {
        return 0;
    }
    return static_cast<int>(st.column_int64(0));
}

bool SessionStore::verify_library_schema(sqlite3* db, std::string& error) const {
    for (const auto& table : kLibraryTables) {
        SqliteStmt st;
        if (!st.prepare(db, "SELECT name FROM pragma_table_info(?) ORDER BY cid", error)) {
            return false;
        }
        st.bind_text(1, table.name);
        std::string columns;
        while (st.step() == SQLITE_ROW) {
            if (!columns.empty()) columns += ',';
            columns += st.column_text(0);
        }
        if (columns != table.columns) {
            error = std::string("estrutura inesperada em ") + table.name;
            return false;
        }
    }
    for (const auto* index : kLibraryIndexes) {
        SqliteStmt st;
        if (!st.prepare(db, "SELECT 1 FROM sqlite_master WHERE type='index' AND name=?", error)) {
            return false;
        }
        st.bind_text(1, index);
        if (st.step() != SQLITE_ROW) {
            error = std::string("índice ausente: ") + index;
            return false;
        }
    }
    return true;
}

bool SessionStore::backup(sqlite3* source, const std::string& destination, std::string& error) {
    struct stat st {};
    if (::lstat(destination.c_str(), &st) == 0) {
        error = "o destino do backup já existe";
        return false;
    }
    sqlite3* dst = nullptr;
    if (sqlite3_open_v2(destination.c_str(), &dst, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX,
                        nullptr)
        != SQLITE_OK) {
        error = dst ? sqlite3_errmsg(dst) : "falha ao criar o backup";
        sqlite3_close(dst);
        return false;
    }
    ::chmod(destination.c_str(), 0600);
    bool ok = false;
    if (auto* job = sqlite3_backup_init(dst, "main", source, "main")) {
        const int rc = sqlite3_backup_step(job, -1);
        sqlite3_backup_finish(job);
        ok = rc == SQLITE_DONE;
    }
    if (!ok) {
        error = std::string("backup incompleto: ") + sqlite3_errmsg(dst);
    } else {
        // Ficheiro único: o backup não depende de WAL nem de SHM para ser lido.
        sqlite3_exec(dst, "PRAGMA journal_mode=DELETE", nullptr, nullptr, nullptr);
        sqlite3_stmt* check = nullptr;
        ok = sqlite3_prepare_v2(dst, "PRAGMA integrity_check", -1, &check, nullptr) == SQLITE_OK
            && sqlite3_step(check) == SQLITE_ROW
            && std::string_view(reinterpret_cast<const char*>(sqlite3_column_text(check, 0))) == "ok";
        sqlite3_finalize(check);
        if (!ok) {
            error = "backup reprovado na verificação de integridade";
        }
    }
    sqlite3_close(dst);
    if (!ok) {
        ::unlink(destination.c_str());
    }
    return ok;
}

bool SessionStore::migrate(std::string& error, bool allow_migration) {
    bool has_sessions = false;
    const int before = read_schema_version(write_.get(), has_sessions);
    stored_schema_ = before;
    if (before > kSchemaVersion) {
        error = "schema mais recente do que esta versão; não migrar nem apagar";
        return false;
    }
    if (before == 0 && has_sessions) {
        error = "banco sem versão de schema; não migrar";
        return false;
    }
    const bool upgrade = before > 0 && before < kSchemaVersion;
    if (upgrade && !allow_migration) {
        error = "Banco no schema " + std::to_string(before) + ". A migração para o schema "
              + std::to_string(kSchemaVersion) + " exige backup e pedido explícito: perflens --migrate-sessions";
        return false;
    }
    if (upgrade) {
        // Cópia consistente (inclui o que está no WAL) antes de qualquer alteração.
        char stamp[32]{};
        const auto now = std::time(nullptr);
        std::tm local{};
        localtime_r(&now, &local);
        std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
        const auto target = paths_.db + ".schema" + std::to_string(before) + '-' + stamp + ".bak";
        if (!backup(write_.get(), target, error)) {
            return false;
        }
        migration_backup_ = target;
    }
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    if (!write_.exec(kSchema, error)) {
        return false;
    }
    if (before > 0 && before < 2) {
        char* msg = nullptr;
        if (sqlite3_exec(write_.get(), "DROP INDEX IF EXISTS idx_samples_metric;", nullptr, nullptr, &msg)
            != SQLITE_OK) {
            error = msg ? msg : sqlite3_errmsg(write_.get());
            sqlite3_free(msg);
            return false;
        }
    }
    if (before < 4 && !write_.exec(kSchemaV4, error)) {
        error = "migração para o schema 4 revertida: " + error;
        return false;
    }
    if (!verify_library_schema(write_.get(), error)) {
        return false;
    }
    if (before < kSchemaVersion) {
        // As chaves estrangeiras novas têm de fechar com o schema existente.
        // Varre o banco inteiro, por isso só corre na criação ou na migração.
        SqliteStmt fk;
        if (!fk.prepare(write_.get(), "PRAGMA foreign_key_check", error)) {
            return false;
        }
        if (fk.step() == SQLITE_ROW) {
            error = "chave estrangeira violada em " + fk.column_text(0);
            return false;
        }
    }
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    "INSERT INTO schema_metadata(key,value) VALUES('schema_version',?) "
                    "ON CONFLICT(key) DO UPDATE SET value=excluded.value",
                    error)) {
        return false;
    }
    st.bind_text(1, std::to_string(kSchemaVersion));
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        return false;
    }
    st.finalize();
    if (!txn.commit()) {
        return false;
    }
    stored_schema_ = kSchemaVersion;
    library_ready_ = true;
    return true;
}

bool SessionStore::pid_alive(int pid, std::int64_t starttime) const {
    const std::string path = "/proc/" + std::to_string(pid) + "/stat";
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line)) {
        return false;
    }
    const auto rparen = line.rfind(')');
    if (rparen == std::string::npos) {
        return false;
    }
    std::istringstream rest(line.substr(rparen + 1));
    std::string tok;
    for (int i = 3; i < 22; ++i) {
        rest >> tok;
    }
    std::int64_t st = 0;
    rest >> st;
    return st == starttime;
}

bool SessionStore::acquire_lease(std::string& error) {
    SqliteStmt st;
    if (!st.prepare(write_.get(), "SELECT pid, starttime FROM writer_lease WHERE id=1", error)) {
        return false;
    }
    if (st.step() == SQLITE_ROW) {
        const int pid = static_cast<int>(st.column_int64(0));
        const auto start = st.column_int64(1);
        if (pid_alive(pid, start) && pid != getpid()) {
            error = "outra instância detém a gravação";
            exclusive_ = false;
            return false;
        }
    }
    st.reset();
    if (!st.prepare(write_.get(),
                    "INSERT INTO writer_lease(id,pid,starttime,heartbeat_unix) VALUES(1,?,?,?) "
                    "ON CONFLICT(id) DO UPDATE SET pid=excluded.pid, starttime=excluded.starttime, "
                    "heartbeat_unix=excluded.heartbeat_unix",
                    error)) {
        return false;
    }
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    st.bind_int64(1, getpid());
    st.bind_int64(2, self_starttime());
    st.bind_int64(3, now);
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        exclusive_ = false;
        return false;
    }
    return true;
}

void SessionStore::release_lease() {
    if (!write_.valid()) {
        return;
    }
    sqlite3_exec(write_.get(), "DELETE FROM writer_lease WHERE id=1", nullptr, nullptr, nullptr);
}

int SessionStore::recover_abandoned() {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_ || !write_.valid()) {
        return 0;
    }
    std::string error;
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    "SELECT id FROM sessions WHERE state IN ('recording','paused','finalizing')", error)) {
        return 0;
    }
    std::vector<std::string> ids;
    while (st.step() == SQLITE_ROW) {
        ids.push_back(st.column_text(0));
    }
    st.finalize();
    int n = 0;
    for (const auto& id : ids) {
        if (update_state(id, RecorderState::Interrupted, static_cast<std::int64_t>(std::time(nullptr)), 0,
                         "instância anterior não está ativa; instante exato da falha desconhecido", error)) {
            ++n;
        }
    }
    return n;
}

bool SessionStore::prepare_writers(std::string& error) {
    auto* db = write_.get();
    return wr_.sel_metric.prepare(
               db, "SELECT id FROM session_metrics WHERE session_id=? AND metric_id=?", error)
        && wr_.ins_metric.prepare(
               db, "INSERT INTO session_metrics(session_id,metric_id,unit) VALUES(?,?,?)", error)
        && wr_.ins_sample.prepare(db,
                                  "INSERT OR IGNORE INTO metric_samples(session_id,metric_row,rel_ns,value,"
                                  "status,freshness,reason) VALUES(?,?,?,?,?,?,?)",
                                  error)
        && wr_.ins_event.prepare(db,
                                 "INSERT INTO session_events(session_id,event_id,type,metric,entity,start_ns,"
                                 "end_ns,active,observed,evidence) VALUES(?,?,?,?,?,?,?,?,?,?) "
                                 "ON CONFLICT(session_id,event_id) DO UPDATE SET end_ns=excluded.end_ns, "
                                 "active=excluded.active, observed=excluded.observed, evidence=excluded.evidence",
                                 error)
        && wr_.ins_diag.prepare(db,
                                "INSERT INTO session_diagnostics(session_id,rule_id,rule_version,entity,title,"
                                "category,observation,hypothesis,limitations,investigate,life,start_ns,"
                                "updated_ns,window_seconds) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
                                "ON CONFLICT(session_id,rule_id,entity) DO UPDATE SET title=excluded.title, "
                                "observation=excluded.observation, hypothesis=excluded.hypothesis, "
                                "limitations=excluded.limitations, life=excluded.life, "
                                "updated_ns=excluded.updated_ns",
                                error)
        && wr_.find_diag.prepare(
               db, "SELECT id FROM session_diagnostics WHERE session_id=? AND rule_id=? AND entity=?", error)
        && wr_.del_evidence.prepare(db, "DELETE FROM diagnostic_evidence WHERE diagnostic_id=?", error)
        && wr_.ins_evidence.prepare(
               db, "INSERT INTO diagnostic_evidence(diagnostic_id,metric_id) VALUES(?,?)", error)
        && wr_.ins_stats.prepare(db,
                                 "INSERT OR REPLACE INTO session_collection_stats(session_id,rel_ns,collect_ms,"
                                 "engine_ms,lua_ms,dropped) VALUES(?,?,?,?,?,?)",
                                 error)
        && wr_.upd_session.prepare(db,
                                   "UPDATE sessions SET sample_count=sample_count+?, last_sample_ns=MAX(COALESCE(last_sample_ns,0),?), "
                                   "bytes_logical=bytes_logical+? WHERE id=?",
                                   error)
        && wr_.heartbeat.prepare(db, "UPDATE writer_lease SET heartbeat_unix=? WHERE id=1", error);
}

void SessionStore::finalize_writers() {
    wr_ = Writers{};
}

void SessionStore::reset_writers() {
    wr_.sel_metric.reset();
    wr_.ins_metric.reset();
    wr_.ins_sample.reset();
    wr_.ins_event.reset();
    wr_.ins_diag.reset();
    wr_.find_diag.reset();
    wr_.del_evidence.reset();
    wr_.ins_evidence.reset();
    wr_.ins_stats.reset();
    wr_.upd_session.reset();
    wr_.heartbeat.reset();
}

void SessionStore::fill_pragmas(PersistenceStats& stats) const {
    auto* db = write_.valid() ? write_.get() : read_.get();
    if (db == nullptr) {
        return;
    }
    sqlite3_stmt* st = nullptr;
    auto one = [&](const char* sql, auto&& take) {
        if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) {
            return;
        }
        if (sqlite3_step(st) == SQLITE_ROW) {
            take(st);
        }
        sqlite3_finalize(st);
        st = nullptr;
    };
    one("PRAGMA journal_mode", [&](sqlite3_stmt* s) {
        const auto* t = reinterpret_cast<const char*>(sqlite3_column_text(s, 0));
        stats.journal_mode = t ? t : "";
    });
    one("PRAGMA synchronous", [&](sqlite3_stmt* s) {
        stats.synchronous = std::to_string(sqlite3_column_int64(s, 0));
    });
    one("PRAGMA wal_autocheckpoint", [&](sqlite3_stmt* s) {
        stats.wal_autocheckpoint = static_cast<int>(sqlite3_column_int64(s, 0));
    });
    one("PRAGMA page_size", [&](sqlite3_stmt* s) { stats.page_size = static_cast<int>(sqlite3_column_int64(s, 0)); });
    one("PRAGMA journal_size_limit", [&](sqlite3_stmt* s) { stats.journal_size_limit = sqlite3_column_int64(s, 0); });
    one("PRAGMA busy_timeout", [&](sqlite3_stmt* s) { stats.busy_timeout_ms = static_cast<int>(sqlite3_column_int64(s, 0)); });
}

bool SessionStore::checkpoint(bool truncate, PersistenceStats& stats, std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!write_.valid()) {
        return true;
    }
    reset_writers();
    stats.checkpoint_result.clear();
    stats.checkpoint_reset_rc = -1;
    const auto t0 = std::chrono::steady_clock::now();
    int logn = 0;
    int ckpt = 0;
    const int rc = sqlite3_wal_checkpoint_v2(write_.get(), nullptr, SQLITE_CHECKPOINT_PASSIVE, &logn, &ckpt);
    int effective_rc = rc;
    if ((truncate || (logn > 0 && ckpt == logn)) && rc == SQLITE_OK) {
        int log2 = 0;
        int ck2 = 0;
        const int mode = truncate ? SQLITE_CHECKPOINT_TRUNCATE : SQLITE_CHECKPOINT_RESTART;
        const int rc2 = sqlite3_wal_checkpoint_v2(write_.get(), nullptr, mode, &log2, &ck2);
        stats.checkpoint_reset_rc = rc2;
        effective_rc = rc2;
        if (rc2 == SQLITE_BUSY || rc2 == SQLITE_LOCKED)
            stats.checkpoint_result = truncate ? "TRUNCATE ocupado após PASSIVE" : "RESTART ocupado após PASSIVE";
    }
    stats.checkpoint_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    stats.wal_frames = logn;
    stats.wal_checkpointed = ckpt;
    stats.wal_pending = std::max(0, logn - ckpt);
    stats.checkpoint_rc = rc;
    ++stats.checkpoints;
    if (effective_rc == SQLITE_OK && (stats.wal_pending == 0 || stats.checkpoint_reset_rc == SQLITE_OK)) {
        ++stats.checkpoints_full;
        if (stats.checkpoint_result.empty()) {
            stats.checkpoint_result = truncate ? "TRUNCATE ok" : "PASSIVE/RESTART ok";
        }
        return true;
    }
    if (effective_rc == SQLITE_OK || effective_rc == SQLITE_BUSY || effective_rc == SQLITE_LOCKED) {
        ++stats.checkpoints_partial;
        if (stats.checkpoint_result.empty()) {
            stats.checkpoint_result = std::string("parcial rc=") + std::to_string(effective_rc) + " pendentes="
                + std::to_string(stats.wal_pending);
        }
        return true;
    }
    error = sqlite3_errmsg(write_.get());
    stats.checkpoint_result = error;
    return false;
}

bool SessionStore::heartbeat(std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_ || wr_.heartbeat.get() == nullptr) {
        return true;
    }
    wr_.heartbeat.reset();
    wr_.heartbeat.bind_int64(1, static_cast<std::int64_t>(std::time(nullptr)));
    const int rc = wr_.heartbeat.step();
    wr_.heartbeat.reset();
    if (rc != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        return false;
    }
    return true;
}

bool SessionStore::insert_session(const SessionSummary& row, const std::string& fingerprint,
                                  std::string& error) {
    std::lock_guard guard(write_mutex_);
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    "INSERT INTO sessions(id,name,description,origin,state,started_unix,ended_unix,"
                    "duration_ns,perflens_version,schema_version,lua_rules_version,interval_ms,"
                    "sample_count,dropped_samples,coverage_ratio,limitations,bytes_logical,"
                    "interrupt_reason,last_sample_ns,hardware_summary,created_unix) "
                    "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    error)) {
        return false;
    }
    st.bind_text(1, row.id);
    st.bind_text(2, row.name);
    st.bind_text(3, row.description);
    st.bind_text(4, row.origin);
    st.bind_text(5, row.state);
    st.bind_int64(6, row.started_unix);
    st.bind_null(7);
    st.bind_null(8);
    st.bind_text(9, row.perflens_version);
    st.bind_int64(10, kSchemaVersion);
    st.bind_text(11, row.lua_rules_version);
    st.bind_int64(12, row.interval_ms);
    st.bind_int64(13, 0);
    st.bind_int64(14, 0);
    st.bind_double(15, 1.0);
    st.bind_text(16, row.limitations);
    st.bind_int64(17, 0);
    st.bind_null(18);
    st.bind_null(19);
    st.bind_text(20, row.hardware_summary);
    st.bind_int64(21, row.started_unix);
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        return false;
    }
    st.reset();
    if (!st.prepare(write_.get(), "INSERT INTO session_environment(session_id,json) VALUES(?,?)", error)) {
        return false;
    }
    st.bind_text(1, row.id);
    st.bind_text(2, fingerprint);
    if (st.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        return false;
    }
    metric_cache_.clear();
    return txn.commit();
}

bool SessionStore::update_state(const std::string& id, RecorderState state, std::int64_t ended_unix,
                                std::int64_t duration_ns, const std::string& reason, std::string& error) {
    std::lock_guard guard(write_mutex_);
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    "UPDATE sessions SET state=?, ended_unix=?, duration_ns=?, interrupt_reason=? WHERE id=?",
                    error)) {
        return false;
    }
    st.bind_text(1, to_string(state));
    if (ended_unix > 0) {
        st.bind_int64(2, ended_unix);
    } else {
        st.bind_null(2);
    }
    if (duration_ns > 0) {
        st.bind_int64(3, duration_ns);
    } else {
        st.bind_null(3);
    }
    if (reason.empty()) {
        st.bind_null(4);
    } else {
        st.bind_text(4, reason);
    }
    st.bind_text(5, id);
    if (st.step() == SQLITE_DONE) return true;
    error = sqlite3_errmsg(write_.get());
    return false;
}

int SessionStore::metric_row(const std::string& session_id, const std::string& metric,
                             const std::string& unit, std::string& error) {
    const auto key = session_id + '\n' + metric;
    if (const auto it = metric_cache_.find(key); it != metric_cache_.end()) {
        return it->second;
    }
    wr_.sel_metric.reset();
    wr_.sel_metric.bind_text_static(1, session_id);
    wr_.sel_metric.bind_text_static(2, metric);
    if (wr_.sel_metric.step() == SQLITE_ROW) {
        const int id = static_cast<int>(wr_.sel_metric.column_int64(0));
        wr_.sel_metric.reset();
        metric_cache_[key] = id;
        return id;
    }
    wr_.sel_metric.reset();
    wr_.ins_metric.reset();
    wr_.ins_metric.bind_text_static(1, session_id);
    wr_.ins_metric.bind_text_static(2, metric);
    wr_.ins_metric.bind_text_static(3, unit);
    if (wr_.ins_metric.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        wr_.ins_metric.reset();
        return -1;
    }
    wr_.ins_metric.reset();
    const int id = static_cast<int>(sqlite3_last_insert_rowid(write_.get()));
    metric_cache_[key] = id;
    return id;
}

bool SessionStore::write_snapshot_body(const std::string& session_id, const PersistSnapshot& snap,
                                       PersistenceStats& stats, std::string& error) {
    std::int64_t n = 0;
    std::uint64_t useful = 0;
    struct OrderedSample {
        int row{0};
        const PersistSample* sample{nullptr};
    };
    std::vector<OrderedSample> ordered;
    ordered.reserve(snap.samples.size());
    bool derived_only = !snap.samples.empty() && snap.events.empty() && snap.diagnostics.empty();
    for (const auto& s : snap.samples) {
        if (s.rel_ns < 0 || (s.value && !std::isfinite(*s.value))) continue;
        derived_only = derived_only && s.metric_id.starts_with("custom.");
        const int row = metric_row(session_id, s.metric_id, s.unit, error);
        if (row < 0) {
            return false;
        }
        ordered.push_back(OrderedSample{row, &s});
    }
    std::sort(ordered.begin(), ordered.end(), [](const OrderedSample& a, const OrderedSample& b) {
        if (a.row != b.row) {
            return a.row < b.row;
        }
        return a.sample->rel_ns < b.sample->rel_ns;
    });
    for (const auto& item : ordered) {
        const auto& s = *item.sample;
        wr_.ins_sample.reset();
        wr_.ins_sample.bind_text_static(1, session_id);
        wr_.ins_sample.bind_int64(2, item.row);
        wr_.ins_sample.bind_int64(3, s.rel_ns);
        if (s.value) {
            wr_.ins_sample.bind_double(4, *s.value);
        } else {
            wr_.ins_sample.bind_null(4);
        }
        wr_.ins_sample.bind_text_static(5, s.status);
        wr_.ins_sample.bind_text_static(6, s.freshness);
        wr_.ins_sample.bind_text_static(7, s.reason);
        if (wr_.ins_sample.step() != SQLITE_DONE) {
            error = sqlite3_errmsg(write_.get());
            wr_.ins_sample.reset();
            return false;
        }
        wr_.ins_sample.reset();
        // Uma nova execução do script no mesmo instante não cria outra observação.
        if (sqlite3_changes(write_.get()) == 0) continue;
        ++n;
        useful += 24 + s.metric_id.size() + s.reason.size();
    }
    for (const auto& e : snap.events) {
        wr_.ins_event.reset();
        wr_.ins_event.bind_text_static(1, session_id);
        wr_.ins_event.bind_text_static(2, e.event_id);
        wr_.ins_event.bind_text_static(3, e.type);
        wr_.ins_event.bind_text_static(4, e.metric);
        wr_.ins_event.bind_text_static(5, e.entity);
        wr_.ins_event.bind_int64(6, e.start_ns);
        wr_.ins_event.bind_int64(7, e.end_ns);
        wr_.ins_event.bind_int64(8, e.active ? 1 : 0);
        wr_.ins_event.bind_double(9, e.observed);
        wr_.ins_event.bind_text_static(10, e.evidence);
        if (wr_.ins_event.step() != SQLITE_DONE) {
            error = sqlite3_errmsg(write_.get());
            wr_.ins_event.reset();
            return false;
        }
        wr_.ins_event.reset();
        useful += 32 + e.event_id.size() + e.evidence.size();
    }
    for (const auto& d : snap.diagnostics) {
        wr_.ins_diag.reset();
        wr_.ins_diag.bind_text_static(1, session_id);
        wr_.ins_diag.bind_text_static(2, d.rule_id);
        wr_.ins_diag.bind_int64(3, d.rule_version);
        wr_.ins_diag.bind_text_static(4, d.entity);
        wr_.ins_diag.bind_text_static(5, d.title);
        wr_.ins_diag.bind_text_static(6, d.category);
        wr_.ins_diag.bind_text_static(7, d.observation);
        wr_.ins_diag.bind_text_static(8, d.hypothesis);
        wr_.ins_diag.bind_text_static(9, d.limitations);
        wr_.ins_diag.bind_text_static(10, d.investigate);
        wr_.ins_diag.bind_text_static(11, d.life);
        wr_.ins_diag.bind_int64(12, d.start_ns);
        wr_.ins_diag.bind_int64(13, d.updated_ns);
        wr_.ins_diag.bind_int64(14, d.window_seconds);
        if (wr_.ins_diag.step() != SQLITE_DONE) {
            error = sqlite3_errmsg(write_.get());
            wr_.ins_diag.reset();
            return false;
        }
        wr_.ins_diag.reset();
        wr_.find_diag.reset();
        wr_.find_diag.bind_text_static(1, session_id);
        wr_.find_diag.bind_text_static(2, d.rule_id);
        wr_.find_diag.bind_text_static(3, d.entity);
        if (wr_.find_diag.step() == SQLITE_ROW) {
            const auto did = wr_.find_diag.column_int64(0);
            wr_.find_diag.reset();
            wr_.del_evidence.reset();
            wr_.del_evidence.bind_int64(1, did);
            (void)wr_.del_evidence.step();
            wr_.del_evidence.reset();
            for (const auto& metric : d.evidence) {
                wr_.ins_evidence.reset();
                wr_.ins_evidence.bind_int64(1, did);
                wr_.ins_evidence.bind_text_static(2, metric);
                (void)wr_.ins_evidence.step();
                wr_.ins_evidence.reset();
            }
        } else {
            wr_.find_diag.reset();
        }
        useful += 48 + d.title.size() + d.observation.size();
    }
    stats.persisted += static_cast<std::uint64_t>(n);
    stats.useful_bytes += useful;
    // Derivadas chegam depois da coleta; não substituir seus custos por zeros.
    if (derived_only) return true;
    wr_.ins_stats.reset();
    wr_.ins_stats.bind_text_static(1, session_id);
    wr_.ins_stats.bind_int64(2, snap.rel_ns);
    wr_.ins_stats.bind_double(3, snap.stats.total_duration_ms);
    wr_.ins_stats.bind_double(4, snap.stats.engine_duration_ms);
    wr_.ins_stats.bind_double(5, snap.stats.lua_duration_ms);
    wr_.ins_stats.bind_int64(6, static_cast<std::int64_t>(snap.stats.dropped_snapshots));
    if (wr_.ins_stats.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        wr_.ins_stats.reset();
        return false;
    }
    wr_.ins_stats.reset();
    return true;
}

bool SessionStore::write_snapshot(const std::string& session_id, const PersistSnapshot& snap,
                                  std::int64_t origin_ns, PersistenceStats& stats, std::string& error) {
    return write_snapshots(session_id, {snap}, origin_ns, stats, error);
}

bool SessionStore::write_snapshots(const std::string& session_id, const std::vector<PersistSnapshot>& snaps,
                                   std::int64_t origin_ns, PersistenceStats& stats, std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (snaps.empty()) {
        return true;
    }
    const auto t0 = std::chrono::steady_clock::now();
    SqliteTxn txn(write_.get(), error, true);
    if (!txn.ok()) {
        return false;
    }
    auto next = stats;
    next.txn_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    SqliteStmt frames_stmt, add_queue, find_queue;
    std::map<std::array<std::uint64_t, 5>, std::int64_t> queue_ids;
    if (std::ranges::any_of(snaps, [](const auto& snap) { return !snap.frames.empty(); })) {
        SqliteStmt frame_origin;
        if (!frame_origin.prepare(write_.get(), "INSERT INTO frame_origins VALUES(?,?) "
                                  "ON CONFLICT(session_id) DO NOTHING", error)) return false;
        frame_origin.bind_text_static(1, session_id);
        frame_origin.bind_int64(2, origin_ns);
        if (frame_origin.step() != SQLITE_DONE) { error = sqlite3_errmsg(write_.get()); return false; }
    }
    std::uint64_t frame_bytes{};
    double wait_acc = 0;
    double frame_wait_sum = 0;
    std::uint64_t frame_count = 0;
    int wait_n = 0;
    const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
    std::int64_t n_total = 0;
    std::int64_t last_ns = snaps.back().rel_ns;
    const auto persisted0 = stats.persisted;
    for (const auto& snap : snaps) {
        if (snap.enqueued_ns > 0 && now_ns > snap.enqueued_ns) {
            wait_acc += static_cast<double>(now_ns - snap.enqueued_ns) / 1'000'000.0;
            ++wait_n;
        }
        const bool has_telemetry = !snap.frame_only || !snap.samples.empty()
            || !snap.events.empty() || !snap.diagnostics.empty();
        if (has_telemetry && !write_snapshot_body(session_id, snap, next, error)) {
            reset_writers();
            return false;
        }
        if (!snap.frames.empty() && !frames_stmt.get() &&
            (!frames_stmt.prepare(write_.get(),
                "INSERT INTO frame_calls(session_id,stream_id,epoch,seq,entry,duration,delay,dropped,result,flags,targets) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?)", error)
            || !add_queue.prepare(write_.get(), "INSERT INTO frame_queues(session_id,pid,process_start,instance,device,queue)"
                " VALUES(?,?,?,?,?,?) ON CONFLICT(session_id,pid,process_start,instance,device,queue) DO NOTHING", error)
            || !find_queue.prepare(write_.get(), "SELECT id FROM frame_queues WHERE session_id=? AND pid=?"
                " AND process_start=? AND instance=? AND device=? AND queue=?", error))) {
            reset_writers();
            return false;
        }
        if (!snap.producers.empty()) {
            // Evidência imutável: a primeira observação do produtor prevalece.
            SqliteStmt producer;
            if (!producer.prepare(write_.get(),
                    "INSERT INTO session_producers(session_id,pid,process_start,comm,declared_app)"
                    " VALUES(?,?,?,?,?) ON CONFLICT(session_id,pid,process_start) DO UPDATE SET"
                    " declared_app=excluded.declared_app"
                    " WHERE session_producers.declared_app IS NULL AND excluded.declared_app IS NOT NULL", error)) {
                reset_writers();
                return false;
            }
            for (const auto& origin : snap.producers) {
                producer.bind_text_static(1, session_id);
                producer.bind_int64(2, origin.pid);
                producer.bind_int64(3, std::bit_cast<std::int64_t>(origin.process_start));
                if (origin.comm.empty()) producer.bind_null(4); else producer.bind_text(4, origin.comm);
                if (origin.declared_app.empty()) producer.bind_null(5); else producer.bind_text(5, origin.declared_app);
                if (producer.step() != SQLITE_DONE) {
                    error = sqlite3_errmsg(write_.get());
                    reset_writers();
                    return false;
                }
                producer.reset();
            }
        }
        for (const auto& frame : snap.frames) {
            const auto& p = frame.call;
            if (!p.target_count || p.target_count > frames::max_targets || p.return_ns < p.enter_ns
                || !p.enter_ns || frame.received_ns < p.return_ns || frame.received_ns > std::uint64_t(now_ns)
                || !p.pid || !p.process_start || !p.instance || !p.device || !p.queue
                || !p.sequence || p.dropped >= p.sequence || !frame.recording_epoch
                || (p.flags & ~(frames::truncated | frames::individual_results | frames::timings_sampled
                                | frames::reconnect))
                || (frame.quality & ~FrameObservation::known_quality)) {
                error = "observação de frame inválida";
                reset_writers();
                return false;
            }
            const std::array key{std::uint64_t(p.pid), p.process_start, p.instance, p.device, p.queue};
            auto queue_id = queue_ids.find(key);
            if (queue_id == queue_ids.end()) {
                for (auto* stmt : {&add_queue, &find_queue}) {
                    stmt->bind_text_static(1, session_id);
                    int i = 2;
                    for (auto val : key) stmt->bind_int64(i++, std::bit_cast<std::int64_t>(val));
                }
                if (add_queue.step() != SQLITE_DONE || find_queue.step() != SQLITE_ROW) {
                    error = sqlite3_errmsg(write_.get());
                    reset_writers();
                    return false;
                }
                queue_id = queue_ids.emplace(key, find_queue.column_int64(0)).first;
                add_queue.reset();
                find_queue.reset();
            }
            frames_stmt.bind_text_static(1, session_id);
            frames_stmt.bind_int64(2, queue_id->second);
            int i = 3;
            for (const auto val : {frame.recording_epoch, p.sequence, p.enter_ns, p.return_ns - p.enter_ns,
                frame.received_ns - p.return_ns, p.dropped, std::uint64_t(std::int64_t(p.result)),
                std::uint64_t((p.flags & ~(frames::timings_sampled | frames::reconnect)) | frame.quality)}) {
                frames_stmt.bind_int64(i++, std::bit_cast<std::int64_t>(val));
            }
            // Schema v3: active targets only, little endian, 8-byte ID + two 4-byte fields.
            const auto bytes = p.target_count * sizeof(frames::Target);
            const auto bind_targets = [&] {
                if constexpr (std::endian::native == std::endian::big) {
                    std::array<frames::Target, frames::max_targets> le{};
                    std::transform(p.targets.begin(), p.targets.begin() + p.target_count, le.begin(), storage_target);
                    return sqlite3_bind_blob(frames_stmt.get(), i, le.data(), int(bytes), SQLITE_TRANSIENT);
                }
                return sqlite3_bind_blob(frames_stmt.get(), i, p.targets.data(), int(bytes), SQLITE_STATIC);
            };
            if (bind_targets()
                != SQLITE_OK || frames_stmt.step() != SQLITE_DONE) {
                error = sqlite3_errmsg(write_.get());
                reset_writers();
                return false;
            }
            frames_stmt.reset();
            ++next.frames_persisted;
            ++frame_count;
            frame_wait_sum += (now_ns - static_cast<std::int64_t>(frame.received_ns)) / 1e6;
            frame_bytes += 9 * 8 + bytes;
        }
        last_ns = std::max(last_ns, snap.rel_ns);
    }
    frames_stmt.finalize();
    add_queue.finalize();
    find_queue.finalize();
    next.useful_bytes += frame_bytes;
    n_total = static_cast<std::int64_t>(next.persisted - persisted0);
    wr_.upd_session.reset();
    wr_.upd_session.bind_int64(1, n_total);
    wr_.upd_session.bind_int64(2, last_ns);
    wr_.upd_session.bind_int64(3, n_total * 48 + static_cast<std::int64_t>(frame_bytes));
    wr_.upd_session.bind_text_static(4, session_id);
    if (wr_.upd_session.step() != SQLITE_DONE) {
        error = sqlite3_errmsg(write_.get());
        wr_.upd_session.reset();
        return false;
    }
    wr_.upd_session.reset();
    const auto t_commit = std::chrono::steady_clock::now();
    if (!txn.commit()) {
        reset_writers();
        return false;
    }
    if (frame_count) {
        const auto commit_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        next.frame_ingest_to_commit_ms = frame_wait_sum / frame_count + (commit_ns - now_ns) / 1e6;
    }
    reset_writers();
    stats = next;
    stats.commit_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_commit).count();
    stats.write_batch_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ++stats.txns;
    stats.snapshots_per_txn = static_cast<int>(snaps.size());
    if (wait_n > 0) {
        stats.queue_wait_ms = wait_acc / static_cast<double>(wait_n);
    }
    return true;
}

std::vector<FrameReplayRow> SessionStore::read_frames(sqlite3* db, const std::string& id,
    std::int64_t cursor, std::int64_t last_cursor, std::int64_t from_ns, std::int64_t to_ns,
    unsigned limit, std::string& error, std::optional<FrameReplayScope> scope) {
    std::vector<FrameReplayRow> rows;
    SqliteStmt stmt;
    std::string sql = "SELECT f.id,f.epoch,q.pid,q.process_start,q.instance,q.device,q.queue,f.seq,f.entry,f.duration,f.delay,"
        "f.dropped,f.result,f.flags,f.targets FROM frame_calls f INDEXED BY ";
    sql += scope ? "idx_frame_stream" : "idx_frame_session";
    sql += " CROSS JOIN frame_queues q ON q.id=f.stream_id AND q.session_id=f.session_id"
           " WHERE f.session_id=?1 AND f.id>?2 AND f.id<=?3 AND f.entry>=?4 AND f.entry<?5 ";
    if (scope) sql += "AND f.stream_id=(SELECT id FROM frame_queues WHERE session_id=?1 AND pid=?7"
                      " AND process_start=?8 AND instance=?9 AND device=?10 AND queue=?11) ";
    sql += "ORDER BY f.id LIMIT ?6";
    if (!stmt.prepare(db, sql, error)) return rows;
    stmt.bind_text(1, id);
    stmt.bind_int64(2, cursor);
    stmt.bind_int64(3, last_cursor);
    stmt.bind_int64(4, from_ns);
    stmt.bind_int64(5, to_ns);
    stmt.bind_int64(6, std::clamp(limit, 1u, 4096u));
    if (scope) {
        int i = 7;
        for (auto v : {std::uint64_t(scope->pid), scope->process_start, scope->instance, scope->device, scope->queue})
            stmt.bind_int64(i++, std::bit_cast<std::int64_t>(v));
    }
    int rc;
    while ((rc = stmt.step()) == SQLITE_ROW) {
        FrameReplayRow row;
        auto& f = row.observation;
        auto& p = f.call;
        const auto v = [&](int i) { return std::uint64_t(stmt.column_int64(i)); };
        row.cursor = stmt.column_int64(0);
        f.recording_epoch = v(1);
        p.pid = std::uint32_t(v(2));
        p.process_start = v(3);
        p.instance = v(4);
        p.device = v(5);
        p.queue = v(6);
        p.sequence = v(7);
        p.enter_ns = v(8);
        const auto bytes = sqlite3_column_bytes(stmt.get(), 14);
        const auto* targets = sqlite3_column_blob(stmt.get(), 14);
        constexpr auto max_ns = std::uint64_t(std::numeric_limits<std::int64_t>::max());
        if (sqlite3_column_type(stmt.get(), 14) != SQLITE_BLOB || !targets
            || bytes < 16 || bytes > 128 || bytes % 16 || !p.enter_ns || !p.pid || v(2) != p.pid
            || !f.recording_epoch || !p.process_start || !p.instance || !p.device || !p.queue
            || !p.sequence || v(11) >= p.sequence || (v(13) & ~std::uint64_t(frames::truncated
                | frames::individual_results | FrameObservation::known_quality))
            || p.enter_ns > max_ns || v(9) > max_ns - p.enter_ns
            || v(10) > max_ns - p.enter_ns - v(9)) {
            error = "registro persistido de frame inválido";
            return {};
        }
        p.return_ns = p.enter_ns + v(9);
        f.received_ns = p.return_ns + v(10);
        p.dropped = v(11);
        p.result = std::int32_t(stmt.column_int64(12));
        p.flags = std::uint32_t(v(13)) & (frames::truncated | frames::individual_results);
        f.quality = std::uint32_t(v(13)) & FrameObservation::known_quality;
        p.target_count = unsigned(bytes / 16);
        std::memcpy(p.targets.data(), targets, bytes);
        if constexpr (std::endian::native == std::endian::big)
            std::transform(p.targets.begin(), p.targets.begin() + p.target_count, p.targets.begin(), storage_target);
        rows.push_back(row);
    }
    if (rc != SQLITE_DONE) { error = sqlite3_errmsg(db); return {}; }
    return rows;
}

bool SessionStore::write_marker(const std::string& session_id, const PersistMarker& marker, std::string& error) {
    std::lock_guard guard(write_mutex_);
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    "INSERT INTO session_markers(session_id,kind,title,description,rel_ns) VALUES(?,?,?,?,?)",
                    error)) {
        return false;
    }
    st.bind_text(1, session_id);
    st.bind_text(2, marker.kind);
    st.bind_text(3, marker.title);
    st.bind_text(4, marker.description);
    st.bind_int64(5, marker.rel_ns);
    return st.step() == SQLITE_DONE;
}

bool SessionStore::bump_dropped(const std::string& session_id, std::int64_t n, std::string& error) {
    std::lock_guard guard(write_mutex_);
    SqliteStmt st;
    if (!st.prepare(write_.get(),
                    "UPDATE sessions SET dropped_samples=dropped_samples+?, "
                    "coverage_ratio=CAST(sample_count AS REAL)/NULLIF(sample_count+dropped_samples+?,0) WHERE id=?",
                    error)) {
        return false;
    }
    st.bind_int64(1, n);
    st.bind_int64(2, n);
    st.bind_text(3, session_id);
    return st.step() == SQLITE_DONE;
}

SessionSummary fill_summary(SqliteStmt& st) {
    SessionSummary s;
    s.id = st.column_text(0);
    s.name = st.column_text(1);
    s.description = st.column_text(2);
    s.origin = st.column_text(3);
    s.state = st.column_text(4);
    s.started_unix = st.column_int64(5);
    s.ended_unix = st.column_int64(6);
    s.duration_ns = st.column_int64(7);
    s.sample_count = st.column_int64(8);
    s.dropped_samples = st.column_int64(9);
    s.coverage_ratio = st.column_double(10);
    s.hardware_summary = st.column_text(11);
    s.interrupt_reason = st.column_text(12);
    s.bytes_logical = st.column_int64(13);
    s.last_sample_ns = st.column_int64(14);
    s.perflens_version = st.column_text(15);
    s.lua_rules_version = st.column_text(16);
    s.interval_ms = static_cast<int>(st.column_int64(17));
    s.limitations = st.column_text(18);
    return s;
}

constexpr const char* kSelectSession =
    "SELECT id,name,description,origin,state,started_unix,ended_unix,duration_ns,sample_count,"
    "dropped_samples,coverage_ratio,hardware_summary,interrupt_reason,bytes_logical,last_sample_ns,"
    "perflens_version,lua_rules_version,interval_ms,limitations FROM sessions";

std::vector<SessionSummary> SessionStore::list() const {
    std::lock_guard lock(query_mutex_);
    std::vector<SessionSummary> out;
    if (!read_.valid()) {
        return out;
    }
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(), std::string(kSelectSession) + " ORDER BY started_unix DESC", error)) {
        return out;
    }
    while (st.step() == SQLITE_ROW) {
        auto row = fill_summary(st);
        SqliteStmt c;
        if (c.prepare(read_.get(),
                      "SELECT (SELECT COUNT(*) FROM session_events WHERE session_id=?),"
                      "(SELECT COUNT(*) FROM session_diagnostics WHERE session_id=?)",
                      error)) {
            c.bind_text(1, row.id);
            c.bind_text(2, row.id);
            if (c.step() == SQLITE_ROW) {
                row.event_count = c.column_int64(0);
                row.diagnostic_count = c.column_int64(1);
            }
        }
        out.push_back(std::move(row));
    }
    return out;
}

std::optional<SessionSummary> SessionStore::get(const std::string& id) const {
    std::lock_guard lock(query_mutex_);
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(), std::string(kSelectSession) + " WHERE id=?", error)) {
        return std::nullopt;
    }
    st.bind_text(1, id);
    if (st.step() != SQLITE_ROW) {
        return std::nullopt;
    }
    return fill_summary(st);
}

bool SessionStore::rename(const std::string& id, const std::string& name, std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_) {
        error = "sem escritor exclusivo";
        return false;
    }
    SqliteStmt st;
    if (!st.prepare(write_.get(), "UPDATE sessions SET name=? WHERE id=?", error)) {
        return false;
    }
    st.bind_text(1, name);
    st.bind_text(2, id);
    return st.step() == SQLITE_DONE;
}

bool SessionStore::remove(const std::string& id, std::string& error) {
    std::lock_guard guard(write_mutex_);
    if (!exclusive_) {
        error = "sem escritor exclusivo";
        return false;
    }
    SqliteStmt st;
    if (!st.prepare(write_.get(), "DELETE FROM sessions WHERE id=?", error)) {
        return false;
    }
    st.bind_text(1, id);
    return st.step() == SQLITE_DONE;
}

SeriesWindow SessionStore::query_series(const std::string& session_id, const std::string& metric,
                                        std::int64_t t0, std::int64_t t1, int max_points,
                                        bool downsample) const {
    const auto tstart = std::chrono::steady_clock::now();
    std::lock_guard lock(query_mutex_);
    SeriesWindow win;
    win.metric_id = metric;
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(),
                    "SELECT s.rel_ns,s.value,s.status,s.freshness,m.unit FROM metric_samples s "
                    "JOIN session_metrics m ON m.id=s.metric_row "
                    "WHERE s.session_id=? AND m.metric_id=? AND s.rel_ns BETWEEN ? AND ? "
                    "ORDER BY s.rel_ns",
                    error)) {
        return win;
    }
    st.bind_text(1, session_id);
    st.bind_text(2, metric);
    st.bind_int64(3, t0);
    st.bind_int64(4, t1);
    std::vector<SeriesPoint> raw;
    while (st.step() == SQLITE_ROW) {
        SeriesPoint p;
        p.rel_ns = st.column_int64(0);
        if (!st.column_null(1) && st.column_text(2) == "available" && st.column_text(3) == "fresh"
            && std::isfinite(st.column_double(1))) {
            p.value = st.column_double(1);
        } else {
            p.gap = true;
        }
        win.unit = st.column_text(4);
        raw.push_back(p);
    }
    if (!downsample || static_cast<int>(raw.size()) <= max_points) {
        win.points = std::move(raw);
    } else {
        win.downsampled = true;
        using Bucket = VisualBucket<std::int64_t>;
        const auto buckets = std::max<std::size_t>(1, std::max(0, max_points) / Bucket::max_output);
        for (std::size_t b = 0; b < buckets; ++b) {
            const std::size_t a = b * raw.size() / buckets;
            const std::size_t z = (b + 1) * raw.size() / buckets;
            if (a >= z) {
                continue;
            }
            Bucket bucket;
            for (auto i = a; i < z; ++i) bucket.add(raw[i].rel_ns, raw[i].value);
            bucket.visit([&](auto t, auto value) {
                win.points.push_back({t, value, !value});
            });
        }
    }
    (void)tstart;
    return win;
}

std::vector<double> SessionStore::query_values(const std::string& session_id, const std::string& metric,
                                               std::int64_t t0, std::int64_t t1) const {
    std::lock_guard lock(query_mutex_);
    std::vector<double> out;
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(),
                    "SELECT s.value FROM metric_samples s JOIN session_metrics m ON m.id=s.metric_row "
                    "WHERE s.session_id=? AND m.metric_id=? AND s.rel_ns BETWEEN ? AND ? "
                    "AND s.status='available' AND s.freshness='fresh' AND s.value IS NOT NULL "
                    "ORDER BY s.rel_ns",
                    error)) {
        return out;
    }
    st.bind_text(1, session_id);
    st.bind_text(2, metric);
    st.bind_int64(3, t0);
    st.bind_int64(4, t1);
    while (st.step() == SQLITE_ROW) {
        out.push_back(st.column_double(0));
    }
    return out;
}

std::vector<MarkerRecord> SessionStore::query_markers(const std::string& session_id) const {
    std::lock_guard lock(query_mutex_);
    std::vector<MarkerRecord> out;
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(),
                    "SELECT id,kind,title,description,rel_ns FROM session_markers WHERE session_id=? "
                    "ORDER BY rel_ns",
                    error)) {
        return out;
    }
    st.bind_text(1, session_id);
    while (st.step() == SQLITE_ROW) {
        MarkerRecord m;
        m.id = st.column_int64(0);
        m.kind = st.column_text(1);
        m.title = st.column_text(2);
        m.description = st.column_text(3);
        m.rel_ns = st.column_int64(4);
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<PersistDiagnostic> SessionStore::query_diagnostics(const std::string& session_id) const {
    std::lock_guard lock(query_mutex_);
    std::vector<PersistDiagnostic> out;
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(),
                    "SELECT id,rule_id,rule_version,entity,title,category,observation,hypothesis,"
                    "limitations,investigate,life,start_ns,updated_ns,window_seconds "
                    "FROM session_diagnostics WHERE session_id=?",
                    error)) {
        return out;
    }
    st.bind_text(1, session_id);
    while (st.step() == SQLITE_ROW) {
        PersistDiagnostic d;
        const auto did = st.column_int64(0);
        d.rule_id = st.column_text(1);
        d.rule_version = static_cast<int>(st.column_int64(2));
        d.entity = st.column_text(3);
        d.title = st.column_text(4);
        d.category = st.column_text(5);
        d.observation = st.column_text(6);
        d.hypothesis = st.column_text(7);
        d.limitations = st.column_text(8);
        d.investigate = st.column_text(9);
        d.life = st.column_text(10);
        d.start_ns = st.column_int64(11);
        d.updated_ns = st.column_int64(12);
        d.window_seconds = static_cast<int>(st.column_int64(13));
        SqliteStmt ev;
        if (ev.prepare(read_.get(), "SELECT metric_id FROM diagnostic_evidence WHERE diagnostic_id=?", error)) {
            ev.bind_int64(1, did);
            while (ev.step() == SQLITE_ROW) {
                d.evidence.push_back(ev.column_text(0));
            }
        }
        out.push_back(std::move(d));
    }
    return out;
}

std::vector<PersistEvent> SessionStore::query_events(const std::string& session_id) const {
    std::lock_guard lock(query_mutex_);
    std::vector<PersistEvent> out;
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(),
                    "SELECT event_id,type,metric,entity,start_ns,end_ns,active,observed,evidence "
                    "FROM session_events WHERE session_id=? ORDER BY start_ns",
                    error)) {
        return out;
    }
    st.bind_text(1, session_id);
    while (st.step() == SQLITE_ROW) {
        PersistEvent e;
        e.event_id = st.column_text(0);
        e.type = st.column_text(1);
        e.metric = st.column_text(2);
        e.entity = st.column_text(3);
        e.start_ns = st.column_int64(4);
        e.end_ns = st.column_int64(5);
        e.active = st.column_int64(6) != 0;
        e.observed = st.column_double(7);
        e.evidence = st.column_text(8);
        out.push_back(std::move(e));
    }
    return out;
}

std::string SessionStore::fingerprint_json(const std::string& id) const {
    std::lock_guard lock(query_mutex_);
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(), "SELECT json FROM session_environment WHERE session_id=?", error)) {
        return {};
    }
    st.bind_text(1, id);
    if (st.step() == SQLITE_ROW) {
        return st.column_text(0);
    }
    return {};
}

std::vector<std::string> SessionStore::metric_ids(const std::string& session_id) const {
    std::lock_guard lock(query_mutex_);
    std::vector<std::string> out;
    std::string error;
    SqliteStmt st;
    if (!st.prepare(read_.get(), "SELECT metric_id FROM session_metrics WHERE session_id=? ORDER BY metric_id",
                    error)) {
        return out;
    }
    st.bind_text(1, session_id);
    while (st.step() == SQLITE_ROW) {
        out.push_back(st.column_text(0));
    }
    return out;
}

PersistenceStats SessionStore::sizes() const {
    PersistenceStats s;
    s.db_bytes = file_size(paths_.db);
    s.wal_bytes = file_size(paths_.db + "-wal");
    s.shm_bytes = file_size(paths_.db + "-shm");
    s.exclusive = exclusive_;
    if (write_mutex_.try_lock()) {
        fill_pragmas(s);
        write_mutex_.unlock();
    }
    return s;
}

std::uint64_t SessionStore::free_bytes() const {
    struct statvfs vfs {};
    if (statvfs(paths_.root.c_str(), &vfs) != 0) {
        return 0;
    }
    return static_cast<std::uint64_t>(vfs.f_bavail) * static_cast<std::uint64_t>(vfs.f_frsize);
}

} // namespace perflens::sessions
