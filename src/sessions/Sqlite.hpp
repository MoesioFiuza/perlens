#pragma once

extern "C" {
#include <sqlite3.h>
}

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace perflens::sessions {

class SqliteDb {
public:
    SqliteDb() = default;
    SqliteDb(const SqliteDb&) = delete;
    SqliteDb& operator=(const SqliteDb&) = delete;
    ~SqliteDb() { close(); }

    [[nodiscard]] bool open(const std::string& path, int flags, std::string& error);
    void close();
    [[nodiscard]] sqlite3* get() const noexcept { return db_; }
    [[nodiscard]] bool valid() const noexcept { return db_ != nullptr; }
    [[nodiscard]] bool exec(std::string_view sql, std::string& error) const;
    [[nodiscard]] const std::string& path() const { return path_; }

private:
    sqlite3* db_{nullptr};
    std::string path_;
};

class SqliteStmt {
public:
    SqliteStmt() = default;
    SqliteStmt(const SqliteStmt&) = delete;
    SqliteStmt& operator=(const SqliteStmt&) = delete;
    SqliteStmt(SqliteStmt&& other) noexcept { *this = std::move(other); }
    SqliteStmt& operator=(SqliteStmt&& other) noexcept;
    ~SqliteStmt() { finalize(); }

    [[nodiscard]] bool prepare(sqlite3* db, std::string_view sql, std::string& error);
    void reset();
    void finalize();
    [[nodiscard]] sqlite3_stmt* get() const noexcept { return stmt_; }

    void bind_null(int i);
    void bind_int64(int i, std::int64_t v);
    void bind_double(int i, double v);
    void bind_text(int i, std::string_view v);
    void bind_text_static(int i, std::string_view v);
    [[nodiscard]] int step();

    [[nodiscard]] std::int64_t column_int64(int i) const;
    [[nodiscard]] double column_double(int i) const;
    [[nodiscard]] std::string column_text(int i) const;
    [[nodiscard]] bool column_null(int i) const;

private:
    sqlite3_stmt* stmt_{nullptr};
};

class SqliteTxn {
public:
    SqliteTxn(sqlite3* db, std::string& error, bool immediate);
    SqliteTxn(const SqliteTxn&) = delete;
    SqliteTxn& operator=(const SqliteTxn&) = delete;
    ~SqliteTxn();
    [[nodiscard]] bool commit();
    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    sqlite3* db_{nullptr};
    std::string* error_{nullptr};
    bool ok_{false};
    bool done_{false};
};

} // namespace perflens::sessions
