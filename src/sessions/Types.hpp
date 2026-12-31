#pragma once

#include "core/telemetry/CollectionStats.hpp"
#include "core/telemetry/MetricSample.hpp"
#include "core/temporal/Events.hpp"
#include "diagnostics/DiagnosticTypes.hpp"
#include "frames/Protocol.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace perflens::sessions {

inline constexpr int kSchemaVersion = 4;
inline constexpr std::uint64_t kGlobalBudgetBytes = 1024ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kSessionBudgetBytes = 256ull * 1024ull * 1024ull;
inline constexpr std::int64_t kMaxDurationNs = 2ll * 3600ll * 1'000'000'000ll;
inline constexpr std::uint64_t kMinFreeBytes = 512ull * 1024ull * 1024ull;
inline constexpr int kQueueLimit = 24;
inline constexpr std::uint64_t kQueueMemoryBytes = 8ull * 1024ull * 1024ull;
inline constexpr int kVisualPoints = 720;
inline constexpr int kPersistMaxSnapshots = 32;
inline constexpr std::uint64_t kPersistMaxBytes = 256ull * 1024ull;
inline constexpr std::int64_t kPersistMaxDelayNs = 2'000'000'000ll;
inline constexpr std::uint64_t kWalBudgetBytes = 64ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kPhysicalBudgetBytes = 512ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kCheckpointWalBytes = 8ull * 1024ull * 1024ull;

enum class RecorderState {
    Idle,
    Recording,
    Paused,
    Finalizing,
    Completed,
    Interrupted,
    Failed
};

[[nodiscard]] inline const char* to_string(RecorderState state) {
    switch (state) {
    case RecorderState::Idle:
        return "idle";
    case RecorderState::Recording:
        return "recording";
    case RecorderState::Paused:
        return "paused";
    case RecorderState::Finalizing:
        return "finalizing";
    case RecorderState::Completed:
        return "completed";
    case RecorderState::Interrupted:
        return "interrupted";
    case RecorderState::Failed:
        return "failed";
    }
    return "idle";
}

[[nodiscard]] inline RecorderState state_from_string(std::string_view s) {
    if (s == "recording") {
        return RecorderState::Recording;
    }
    if (s == "paused") {
        return RecorderState::Paused;
    }
    if (s == "finalizing") {
        return RecorderState::Finalizing;
    }
    if (s == "completed") {
        return RecorderState::Completed;
    }
    if (s == "interrupted") {
        return RecorderState::Interrupted;
    }
    if (s == "failed") {
        return RecorderState::Failed;
    }
    return RecorderState::Idle;
}

struct WorkloadMeta {
    std::string application;
    std::string version;
    std::string proton;
    std::string resolution;
    std::string graphics;
    std::string workload_type;
    std::string notes;
};

struct SessionSummary {
    std::string id;
    std::string name;
    std::string description;
    std::string origin;
    std::string state;
    std::int64_t started_unix{0};
    std::int64_t ended_unix{0};
    std::int64_t duration_ns{0};
    std::int64_t last_sample_ns{0};
    std::int64_t sample_count{0};
    std::int64_t dropped_samples{0};
    double coverage_ratio{0.0};
    std::string hardware_summary;
    std::string interrupt_reason;
    std::int64_t bytes_logical{0};
    std::int64_t event_count{0};
    std::int64_t diagnostic_count{0};
    std::string perflens_version;
    std::string lua_rules_version;
    int interval_ms{1000};
    std::string limitations;
};

struct PersistSample {
    std::string metric_id;
    std::string entity;
    std::string unit;
    std::optional<double> value;
    std::int64_t rel_ns{0};
    std::string status;
    std::string freshness;
    std::string reason;
};

struct PersistMarker {
    std::string kind;
    std::string title;
    std::string description;
    std::int64_t rel_ns{0};
};

struct PersistEvent {
    std::string event_id;
    std::string type;
    std::string metric;
    std::string entity;
    std::int64_t start_ns{0};
    std::int64_t end_ns{0};
    bool active{true};
    double observed{0.0};
    std::string evidence;
};

struct PersistDiagnostic {
    std::string rule_id;
    int rule_version{1};
    std::string entity;
    std::string title;
    std::string category;
    std::string observation;
    std::string hypothesis;
    std::string limitations;
    std::string investigate;
    std::string life;
    std::int64_t start_ns{0};
    std::int64_t updated_ns{0};
    int window_seconds{60};
    std::vector<std::string> evidence;
};

struct FrameObservation {
    static constexpr std::uint32_t clock_regression = 1u << 16u;
    static constexpr std::uint32_t source_gap = 1u << 17u;
    static constexpr std::uint32_t known_quality = clock_regression | source_gap;
    frames::Present call;
    std::uint64_t received_ns{};
    std::uint64_t recording_epoch{};
    std::uint32_t quality{};
};

struct FrameReplayRow {
    std::int64_t cursor{};
    FrameObservation observation;
};

struct FrameReplayScope {
    std::uint32_t pid{};
    std::uint64_t process_start{}, instance{}, device{}, queue{};
};

// Evidência capturada: produtor autenticado pelas credenciais Unix do socket.
// comm e declared_app vazios significam "não registrado".
struct ProducerRecord {
    std::uint32_t pid{};
    std::uint64_t process_start{};
    std::string comm;
    std::string declared_app;
};

// Associação editável entre sessão e aplicação (steam:<appid> | native:<uuid> | epic:<app_name>).
struct SessionApplication {
    std::string app_id;
    std::string app_name;
    std::string role;   // primary | secondary
    std::string source; // launcher | manual
    std::int64_t updated_unix{0};
};

// Estado da decisão de associação, em session_metadata["assoc.state"].
// Ausente: associação automática ainda não avaliada.
inline constexpr const char* kAssocKey = "assoc.state";
inline constexpr const char* kAssocAuto = "auto";         // aplicada a partir do launcher
inline constexpr const char* kAssocManual = "manual";     // escolhida pelo usuário
inline constexpr const char* kAssocRejected = "rejected"; // automática removida pelo usuário
inline constexpr const char* kAssocNone = "none";         // mantida sem associação

struct FrameQueueRef {
    std::int64_t id{0}; // frame_queues.id, estável enquanto a sessão existir
    std::uint32_t pid{};
    std::uint64_t process_start{}, instance{}, device{}, queue{};
};

struct LibraryEntry {
    SessionSummary summary;
    std::vector<SessionApplication> applications;
    std::vector<ProducerRecord> producers;
    std::vector<FrameQueueRef> queues;
    std::vector<std::pair<std::string, std::string>> metadata;
    std::string environment_json;

    [[nodiscard]] std::string meta(std::string_view key) const {
        for (const auto& [k, v] : metadata) {
            if (k == key) return v;
        }
        return {};
    }
};

struct SummaryKey {
    std::string session_id;
    std::int64_t queue_id{0};     // 0: resumo sem stream (só telemetria)
    std::uint64_t swapchain{0};   // 0: todos os alvos da fila
    std::int64_t t0_ns{0};
    std::int64_t t1_ns{0};        // 0,0: sessão inteira
    std::string method;
};

struct SummaryRecord {
    SummaryKey key;
    std::int64_t source_last_id{0}; // maior frame_calls.id considerado
    std::int64_t source_frames{0};
    std::string status;
    std::string payload;
    std::int64_t computed_unix{0};
};

inline constexpr int kSummaryCachePerQueue = 8;

struct PersistSnapshot {
    std::int64_t rel_ns{0};
    std::int64_t wall_unix{0};
    std::vector<PersistSample> samples;
    std::vector<PersistEvent> events;
    std::vector<PersistDiagnostic> diagnostics;
    perflens::core::CollectionStats stats;
    std::int64_t enqueued_ns{0};
    std::vector<FrameObservation> frames;
    std::vector<ProducerRecord> producers;
    bool frame_only{};
};

struct PersistenceStats {
    int queue_depth{0};
    int queue_peak{0};
    std::uint64_t queue_bytes{0};
    std::uint64_t queue_bytes_peak{0};
    double write_batch_ms{0.0};
    double txn_ms{0.0};
    double commit_ms{0.0};
    double checkpoint_ms{0.0};
    double queue_wait_ms{0.0};
    double frame_ingest_to_commit_ms{0.0};
    double persist_per_s{0.0};
    double useful_bytes_per_s{0.0};
    double io_write_bytes_per_s{0.0};
    double txn_per_s{0.0};
    double writer_cpu_percent{0.0};
    double finalize_ms{0.0};
    std::uint64_t persisted{0};
    std::uint64_t frames_persisted{0};
    std::uint64_t frames_dropped{0};
    std::uint64_t useful_bytes{0};
    std::uint64_t io_write_bytes{0};
    std::uint64_t checkpoints{0};
    std::uint64_t txns{0};
    std::uint64_t dropped{0};
    std::uint64_t db_bytes{0};
    std::uint64_t wal_bytes{0};
    std::uint64_t shm_bytes{0};
    std::uint64_t wal_bytes_peak{0};
    double writer_cpu_ms{0.0};
    int snapshots_per_txn{0};
    int wal_frames{0};
    int wal_checkpointed{0};
    int wal_pending{0};
    int checkpoint_rc{0};
    int checkpoint_reset_rc{-1};
    std::uint64_t checkpoints_full{0};
    std::uint64_t checkpoints_partial{0};
    double write_amp{0.0};
    std::string checkpoint_result;
    std::string journal_mode;
    std::string synchronous;
    int wal_autocheckpoint{-1};
    int page_size{0};
    std::int64_t journal_size_limit{0};
    int busy_timeout_ms{0};
    double query_ms{0.0};
    double compare_ms{0.0};
    bool exclusive{false};
    bool coverage_loss{false};
    std::string last_error;
};

struct SeriesPoint {
    std::int64_t rel_ns{0};
    std::optional<double> value;
    bool gap{false};
};

struct SeriesWindow {
    std::string metric_id;
    std::string unit;
    std::vector<SeriesPoint> points;
    bool downsampled{false};
};

struct CompareRow {
    std::string metric_id;
    std::string unit;
    double a_mean{0};
    double b_mean{0};
    double a_median{0};
    double b_median{0};
    double a_p95{0};
    double b_p95{0};
    bool p95_valid{false};
    double a_p99{0};
    double b_p99{0};
    bool p99_valid{false};
    double a_min{0};
    double b_min{0};
    double a_max{0};
    double b_max{0};
    double a_var{0};
    double b_var{0};
    double abs_mean{0};
    double rel_mean{0};
    bool rel_valid{false};
    std::string note;
};

struct CompareResult {
    std::string context; // compatible | differences | insufficient
    std::vector<std::string> fingerprint_diffs;
    std::vector<CompareRow> rows;
    std::string limitations;
    double cost_ms{0.0};
};

struct MarkerRecord {
    std::int64_t id{0};
    std::string kind;
    std::string title;
    std::string description;
    std::int64_t rel_ns{0};
};

} // namespace perflens::sessions
