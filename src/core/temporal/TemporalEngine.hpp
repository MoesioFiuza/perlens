#pragma once

#include "Evidence.hpp"
#include "TimeSeriesStore.hpp"
#include "core/telemetry/TelemetrySnapshot.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::temporal {

class TemporalEngine {
public:
    static constexpr double kBudgetMs = 4.0;

    void ingest(const core::TelemetrySnapshot& snapshot);
    void ingest_live(const core::TelemetrySnapshot& snapshot);
    void refresh_view();
    [[nodiscard]] bool available_at_cursor(const std::string& id) const {
        return !store_.unavailable(id, cursor_ns_);
    }
    [[nodiscard]] const EvidencePack& live_evidence() const { return live_; }

    void set_window_seconds(int seconds);
    void set_follow_live(bool follow);
    void set_cursor_ns(std::int64_t ns);
    void set_selected_metrics(std::vector<std::string> ids);

    [[nodiscard]] int window_seconds() const noexcept { return window_seconds_; }
    [[nodiscard]] bool follow_live() const noexcept { return follow_live_; }
    [[nodiscard]] std::int64_t cursor_ns() const noexcept { return cursor_ns_; }
    [[nodiscard]] bool cursor_expired() const noexcept { return cursor_expired_; }
    [[nodiscard]] std::int64_t window_start_ns() const noexcept { return window_start_ns_; }
    [[nodiscard]] std::int64_t window_end_ns() const noexcept { return window_end_ns_; }
    [[nodiscard]] const std::vector<std::string>& selected_metrics() const { return selected_; }
    [[nodiscard]] const EvidencePack& evidence() const { return evidence_; }
    [[nodiscard]] const std::vector<TemporalEvent>& events() const { return events_; }
    [[nodiscard]] std::vector<SamplePoint> series(const std::string& id) const;
    [[nodiscard]] double engine_ms() const noexcept { return last_engine_ms_; }
    [[nodiscard]] bool deferred() const noexcept { return deferred_; }
    [[nodiscard]] std::size_t stored_samples() const { return store_.stored_samples(); }
    [[nodiscard]] std::string unit(const std::string& id) const { return store_.unit(id); }

private:
    EvidencePack analyze(const std::vector<std::string>& metrics, int seconds, std::int64_t end,
                         std::chrono::steady_clock::time_point start, bool live) const;
    void detect(const core::TelemetrySnapshot& snapshot);
    void close_event(TemporalEvent& event, std::int64_t now_ns);
    TemporalEvent* active(EventType type, const std::string& metric);

    TimeSeriesStore store_;
    std::unordered_map<std::string, std::int64_t> reused_ns_;
    std::unordered_map<std::string, std::int64_t> last_evaluated_;
    std::vector<std::string> selected_{"cpu.utilization", "gpu.utilization", "memory.used_ratio",
                                      "storage.read_bytes_per_s"};
    std::vector<TemporalEvent> events_;
    std::unordered_map<std::string, std::int64_t> cooldown_until_;
    std::uint64_t event_seq_{0};
    EvidencePack evidence_;
    EvidencePack live_;
    int window_seconds_{60};
    bool follow_live_{true};
    std::int64_t cursor_ns_{0};
    std::int64_t window_start_ns_{0};
    std::int64_t window_end_ns_{0};
    bool cursor_expired_{false};
    bool deferred_{false};
    double last_engine_ms_{0.0};
    std::int64_t last_fresh_ns_{0};
};

} // namespace perflens::temporal
