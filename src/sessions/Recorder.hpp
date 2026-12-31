#pragma once

#include "Database.hpp"
#include "Types.hpp"
#include "core/telemetry/TelemetrySnapshot.hpp"
#include "core/temporal/Events.hpp"
#include "diagnostics/DiagnosticTypes.hpp"
#include "platform/linux/SystemIdentity.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <set>
#include <stop_token>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace perflens::sessions {

class Recorder {
public:
    explicit Recorder(bool demonstration);
    ~Recorder();

    [[nodiscard]] bool open(std::string& error);
    void close();

    [[nodiscard]] bool start(std::string name, std::string description, WorkloadMeta workload,
                             const core::TelemetrySnapshot& snapshot,
                             const platform::linuxos::SystemIdentity& identity,
                             std::string_view qt_version, std::string_view lua_manifest,
                             int interval_ms, std::string& error);
    void pause();
    void resume();
    void stop();
    void add_marker(PersistMarker marker);
    void ingest(const core::TelemetrySnapshot& snapshot,
                const std::vector<diagnostics::DiagnosticRecord>& diagnostics,
                const std::vector<temporal::TemporalEvent>& events);
    struct DerivedSample {
        std::int64_t at_ns;
        PersistSample sample;
    };
    struct RecordingPoint {
        std::string origin, session;
        std::uint64_t generation;
        std::int64_t at_ns;
    };
    [[nodiscard]] std::optional<RecordingPoint> recording_point(std::string_view origin, std::int64_t at_ns) const;
    void ingest_derived(const RecordingPoint& point, std::vector<DerivedSample> samples);
    bool ingest_frames(std::vector<FrameObservation> observations, std::vector<ProducerRecord> producers = {});

    [[nodiscard]] RecorderState state() const;
    [[nodiscard]] PersistenceStats stats() const;
    [[nodiscard]] SessionSummary current() const;
    [[nodiscard]] std::int64_t recording_elapsed_ns() const;
    [[nodiscard]] std::int64_t recording_elapsed_ns_unlocked() const;
    [[nodiscard]] bool exclusive() const;
    [[nodiscard]] SessionStore& store() { return store_; }
    [[nodiscard]] const SessionStore& store() const { return store_; }
    [[nodiscard]] bool demonstration() const noexcept { return demonstration_; }

private:
    struct Control {
        enum Kind { Pause, Resume, Stop, Marker } kind{Stop};
        PersistMarker marker{};
        std::string reason{};
    };
    struct QueuedSnapshot {
        PersistSnapshot snapshot;
        std::uint64_t bytes;
    };

    void writer_loop(std::stop_token stop);
    void enqueue_control(Control control);
    bool enqueue_locked(PersistSnapshot&& snapshot, std::uint64_t bytes);
    void update_queue_locked();
    [[nodiscard]] static PersistSnapshot compact(const core::TelemetrySnapshot& snapshot,
                                                 const std::vector<diagnostics::DiagnosticRecord>& diagnostics,
                                                 const std::vector<temporal::TemporalEvent>& events,
                                                 std::int64_t origin_ns);
    void filter_redundant(PersistSnapshot& packed);
    void check_budgets();
    void sample_writer_costs(PersistenceStats& st);
    [[nodiscard]] bool drain_snapshots(std::vector<PersistSnapshot>& batch, std::string& error);

    bool demonstration_{false};
    SessionStore store_;
    RecorderState state_{RecorderState::Idle};
    SessionSummary current_{};
    std::int64_t origin_ns_{0};
    std::uint64_t recording_generation_{};
    std::int64_t segment_start_ns_{}, last_telemetry_ns_{};
    std::uint64_t frame_epoch_{}, frame_floor_ns_{};
    bool accepting_{false};
    bool stopping_{false};
    std::set<std::pair<std::uint32_t, std::uint64_t>> announced_producers_;
    std::set<std::pair<std::uint32_t, std::uint64_t>> identified_producers_;
    PersistenceStats stats_{};
    std::mutex lifecycle_mutex_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<QueuedSnapshot> samples_;
    std::deque<Control> controls_;
    std::jthread writer_;
    mutable std::unordered_map<std::string, std::string> last_diag_life_;
    std::unordered_map<std::string, std::int64_t> last_diag_updated_;
    using EventState = std::tuple<std::int64_t, bool, double, std::string>;
    std::unordered_map<std::string, EventState> last_events_;
    std::int64_t pending_dropped_{0};
    std::uint64_t queue_bytes_{0};
    std::int64_t last_rel_ns_{0};
    std::chrono::steady_clock::time_point rec_origin_{};
    std::chrono::steady_clock::time_point pause_origin_{};
    std::int64_t pause_accum_ns_{0};
    std::int64_t frozen_elapsed_ns_{0};
    long writer_tid_{0};
    std::uint64_t writer_ticks_{0};
    std::chrono::steady_clock::time_point writer_cpu_t_{};
    std::uint64_t last_io_write_{0};
    std::uint64_t last_persisted_{0};
    std::uint64_t last_useful_{0};
    std::uint64_t last_txns_{0};
    std::chrono::steady_clock::time_point rate_t_{};
    std::chrono::steady_clock::time_point last_heartbeat_{};
    std::chrono::steady_clock::time_point last_sizes_{};
    std::chrono::steady_clock::time_point last_budget_{};
    std::chrono::steady_clock::time_point last_checkpoint_{};
    std::int64_t persist_delay_ns_{kPersistMaxDelayNs};
};

} // namespace perflens::sessions
