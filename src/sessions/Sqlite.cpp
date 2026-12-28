#include "Sqlite.hpp"

namespace perflens::sessions {

bool SqliteDb::open(const std::string& path, int flags, std::string& error) {
    close();
    path_ = path;
    const int rc = sqlite3_open_v2(path.c_str(), &db_, flags, nullptr);
    if (rc != SQLITE_OK) {
        error = db_ ? sqlite3_errmsg(db_) : "sqlite3_open falhou";
        close();
        return false;
    }
    sqlite3_busy_timeout(db_, 3000);
    sqlite3_extended_result_codes(db_, 1);
    return true;
}

void SqliteDb::close() {
    if (db_ != nullptr) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool SqliteDb::exec(std::string_view sql, std::string& error) const {
    if (db_ == nullptr) {
        error = "base fechada";
        return false;
    }
    char* msg = nullptr;
    const int rc = sqlite3_exec(db_, std::string(sql).c_str(), nullptr, nullptr, &msg);
    if (rc != SQLITE_OK) {
        error = msg ? msg : sqlite3_errmsg(db_);
        sqlite3_free(msg);
        return false;
    }
    return true;
}

SqliteStmt& SqliteStmt::operator=(SqliteStmt&& other) noexcept {
    if (this != &other) {
        finalize();
        stmt_ = other.stmt_;
        other.stmt_ = nullptr;
    }
    return *this;
}

bool SqliteStmt::prepare(sqlite3* db, std::string_view sql, std::string& error) {
    finalize();
    const int rc = sqlite3_prepare_v2(db, sql.data(), static_cast<int>(sql.size()), &stmt_, nullptr);
    if (rc != SQLITE_OK) {
        error = sqlite3_errmsg(db);
        stmt_ = nullptr;
        return false;
    }
    return true;
}

void SqliteStmt::reset() {
    if (stmt_ != nullptr) {
        sqlite3_reset(stmt_);
        sqlite3_clear_bindings(stmt_);
    }
}

void SqliteStmt::finalize() {
    if (stmt_ != nullptr) {
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
    }
}

void SqliteStmt::bind_null(int i) { sqlite3_bind_null(stmt_, i); }
void SqliteStmt::bind_int64(int i, std::int64_t v) { sqlite3_bind_int64(stmt_, i, v); }
void SqliteStmt::bind_double(int i, double v) { sqlite3_bind_double(stmt_, i, v); }
void SqliteStmt::bind_text(int i, std::string_view v) {
    sqlite3_bind_text(stmt_, i, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
}
void SqliteStmt::bind_text_static(int i, std::string_view v) {
    sqlite3_bind_text(stmt_, i, v.data(), static_cast<int>(v.size()), SQLITE_STATIC);
}
int SqliteStmt::step() { return sqlite3_step(stmt_); }
std::int64_t SqliteStmt::column_int64(int i) const { return sqlite3_column_int64(stmt_, i); }
double SqliteStmt::column_double(int i) const { return sqlite3_column_double(stmt_, i); }
bool SqliteStmt::column_null(int i) const { return sqlite3_column_type(stmt_, i) == SQLITE_NULL; }
std::string SqliteStmt::column_text(int i) const {
    const auto* t = reinterpret_cast<const char*>(sqlite3_column_text(stmt_, i));
    return t ? std::string(t) : std::string{};
}

SqliteTxn::SqliteTxn(sqlite3* db, std::string& error, bool immediate)
    : db_(db)
    , error_(&error) {
    const char* sql = immediate ? "BEGIN IMMEDIATE" : "BEGIN";
    char* msg = nullptr;
    ok_ = sqlite3_exec(db_, sql, nullptr, nullptr, &msg) == SQLITE_OK;
    if (!ok_) {
        *error_ = msg ? msg : sqlite3_errmsg(db_);
        sqlite3_free(msg);
    }
}

SqliteTxn::~SqliteTxn() {
    if (ok_ && !done_ && db_ != nullptr) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
    }
}

bool SqliteTxn::commit() {
    if (!ok_ || done_) {
        return false;
    }
    char* msg = nullptr;
    const int rc = sqlite3_exec(db_, "COMMIT", nullptr, nullptr, &msg);
    done_ = true;
    if (rc != SQLITE_OK) {
        *error_ = msg ? msg : sqlite3_errmsg(db_);
        sqlite3_free(msg);
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        return false;
    }
    return true;
}

} // namespace perflens::sessions
