#pragma once

#include "Paths.hpp"
#include "Sqlite.hpp"
#include "Types.hpp"

#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::sessions {

class SessionStore {
public:
    SessionStore() = default;
    ~SessionStore();

    [[nodiscard]] bool open(const DataPaths& paths, bool want_exclusive, std::string& error);
    void close();

    [[nodiscard]] bool exclusive() const noexcept { return exclusive_; }
    [[nodiscard]] int recover_abandoned();

    [[nodiscard]] bool insert_session(const SessionSummary& row, const std::string& fingerprint,
                                      std::string& error);
    [[nodiscard]] bool update_state(const std::string& id, RecorderState state, std::int64_t ended_unix,
                                    std::int64_t duration_ns, const std::string& reason, std::string& error);
    [[nodiscard]] bool write_snapshot(const std::string& session_id, const PersistSnapshot& snap,
                                      std::int64_t origin_ns, PersistenceStats& stats, std::string& error);
    [[nodiscard]] bool write_snapshots(const std::string& session_id,
                                       const std::vector<PersistSnapshot>& snaps, std::int64_t origin_ns,
                                       PersistenceStats& stats, std::string& error);
    [[nodiscard]] bool checkpoint(bool truncate, PersistenceStats& stats, std::string& error);
    [[nodiscard]] bool write_marker(const std::string& session_id, const PersistMarker& marker,
                                    std::string& error);
    [[nodiscard]] bool bump_dropped(const std::string& session_id, std::int64_t n, std::string& error);
    [[nodiscard]] bool heartbeat(std::string& error);

    [[nodiscard]] std::vector<SessionSummary> list() const;
    [[nodiscard]] std::optional<SessionSummary> get(const std::string& id) const;
    [[nodiscard]] static std::vector<FrameReplayRow> read_frames(sqlite3* db, const std::string& id,
        std::int64_t cursor, std::int64_t last_cursor, std::int64_t from_ns, std::int64_t to_ns,
        unsigned limit, std::string& error, std::optional<FrameReplayScope> scope = {});
    [[nodiscard]] bool rename(const std::string& id, const std::string& name, std::string& error);
    [[nodiscard]] bool remove(const std::string& id, std::string& error);

    [[nodiscard]] SeriesWindow query_series(const std::string& session_id, const std::string& metric,
                                            std::int64_t t0, std::int64_t t1, int max_points,
                                            bool downsample) const;
    [[nodiscard]] std::vector<double> query_values(const std::string& session_id, const std::string& metric,
                                                   std::int64_t t0, std::int64_t t1) const;
    [[nodiscard]] std::vector<MarkerRecord> query_markers(const std::string& session_id) const;
    [[nodiscard]] std::vector<PersistDiagnostic> query_diagnostics(const std::string& session_id) const;
    [[nodiscard]] std::vector<PersistEvent> query_events(const std::string& session_id) const;
    [[nodiscard]] std::string fingerprint_json(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> metric_ids(const std::string& session_id) const;

    [[nodiscard]] PersistenceStats sizes() const;
    [[nodiscard]] std::uint64_t free_bytes() const;
    [[nodiscard]] const std::string& db_path() const { return paths_.db; }

private:
    [[nodiscard]] int metric_row(const std::string& session_id, const std::string& metric,
                                 const std::string& unit, std::string& error);
    [[nodiscard]] bool write_snapshot_body(const std::string& session_id, const PersistSnapshot& snap,
                                           PersistenceStats& stats, std::string& error);
    void apply_pragmas(sqlite3* db);
    [[nodiscard]] bool migrate(std::string& error);
    [[nodiscard]] bool prepare_writers(std::string& error);
    void finalize_writers();
    void reset_writers();
    void fill_pragmas(PersistenceStats& stats) const;
    [[nodiscard]] bool acquire_lease(std::string& error);
    void release_lease();
    [[nodiscard]] bool pid_alive(int pid, std::int64_t starttime) const;

    struct Writers {
        SqliteStmt sel_metric;
        SqliteStmt ins_metric;
        SqliteStmt ins_sample;
        SqliteStmt ins_event;
        SqliteStmt ins_diag;
        SqliteStmt find_diag;
        SqliteStmt del_evidence;
        SqliteStmt ins_evidence;
        SqliteStmt ins_stats;
        SqliteStmt upd_session;
        SqliteStmt heartbeat;
    };

    DataPaths paths_{};
    SqliteDb write_;
    SqliteDb read_;
    Writers wr_{};
    int lock_fd_{-1};
    bool exclusive_{false};
    bool leased_{false};
    mutable std::recursive_mutex write_mutex_;
    mutable std::mutex query_mutex_;
    mutable std::unordered_map<std::string, int> metric_cache_;
};

} // namespace perflens::sessions
