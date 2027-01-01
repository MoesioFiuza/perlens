#pragma once

#include "Database.hpp"
#include "Types.hpp"

#include "core/temporal/Statistics.hpp"
#include "frames/Analytics.hpp"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace perflens::sessions {

inline constexpr const char* kFrameCompareMethod = "performance-comparison/3";
inline constexpr const char* kCaptureSemantics = "vkQueuePresentKHR downstream Present";

struct DeclaredGraphics {
    std::string game;
    std::string api;
    std::string proton;
    std::string output_res;
    std::string internal_res;
    std::string preset;
    std::string upscaler;
    std::string quality;
    std::string fg;
    std::string fg_mul;
    std::string optiscaler;
    std::string optiscaler_ver;
    std::string vsync;
    std::string fps_limit;
    std::string rt;
    std::string scenario;
    std::string notes;
};

struct EnvFact {
    std::string key;
    std::string value;
    std::string source; // detected | declared | unknown
};

struct FrameStreamInfo {
    FrameReplayScope scope{};
    std::uint64_t swapchain{0};
    std::int64_t presentations{0};
    std::int64_t first_ns{0};
    std::int64_t last_ns{0};
    std::int64_t last_cursor{0};
    std::string identity;
    std::string comm;
    std::string declared_app;
    std::vector<std::uint64_t> targets;
};

struct MetricPair {
    std::string id;
    std::string unit;
    bool lower_better{false};
    std::optional<double> a;
    std::optional<double> b;
    std::optional<double> abs_diff;
    std::optional<double> pct_diff;
    std::string note;
};

struct ComparabilityItem {
    std::string field;
    std::string a;
    std::string b;
    std::string status; // corresponding | different | unknown
};

struct HistogramCompare {
    std::vector<double> edges_ms;
    std::vector<double> density_a;
    std::vector<double> density_b;
    std::vector<std::size_t> count_a;
    std::vector<std::size_t> count_b;
    std::vector<double> ecdf_x_ms;
    std::vector<double> ecdf_a;
    std::vector<double> ecdf_b;
};

struct PowerAccount {
    std::string source;
    std::optional<double> mean_w;
    std::optional<double> max_w;
    std::optional<double> energy_j;
    std::optional<double> presents_per_j;
    std::optional<double> j_per_present;
    std::int64_t valid_ns{0};
    std::int64_t gaps_skipped{0};
    std::int64_t matched_presentations{0};
    std::int64_t matched_ns{0};
    std::optional<double> matched_energy_j;
    std::string limitation;
};

struct ComparePoint {
    std::int64_t time_ns{};
    std::optional<double> value;
    std::optional<double> lo;
    std::optional<double> hi;
    std::optional<double> min;
    std::optional<double> max;
};

struct FrameDistribution {
    static constexpr std::size_t block = 512;
    std::vector<std::uint32_t> sorted_ns;
    std::vector<std::uint64_t> block_prefix;
    std::vector<double> cdf;
    [[nodiscard]] std::uint64_t sum_above(double budget_ns) const;
    [[nodiscard]] std::size_t within(double budget_ns) const;
};

struct FrameSideStats {
    SessionSummary summary;
    FrameStreamInfo stream;
    DeclaredGraphics declared;
    std::vector<EnvFact> environment;
    frames::Statistics frametime;
    std::int64_t presentations{0};
    std::int64_t gaps{0};
    std::int64_t losses{0};
    std::int64_t interval_ns{0};
    std::int64_t observed_ns{0};
    double events_per_min{0};
    double time_above_ms{0};
    std::int64_t spikes{0};
    std::int64_t sequences{0};
    std::int64_t sustained{0};
    std::map<std::string, temporal::SeriesStats> hardware;
    PowerAccount gpu_power;
    PowerAccount cpu_power;
    std::vector<double> series_ft_ms;
    std::vector<double> series_t_s;
    std::vector<double> series_n;
    std::vector<double> fps_t_s;
    std::vector<double> fps_n;
    std::vector<double> series_power_w;
    std::vector<double> series_power_t_s;
    std::map<std::string, std::vector<ComparePoint>> plots;
    std::shared_ptr<const FrameDistribution> distribution;
    std::optional<double> temporal_coverage;
    std::optional<double> capture_coverage;
    std::optional<double> energy_coverage;
    std::int64_t range_begin_ns{}, range_end_ns{};
    bool relative_to_stream{false};
    bool telemetry_limited{false};
    bool stream_required{false};
    std::string capture_semantics{kCaptureSemantics};
    std::string protocol_version{"1"};
    int swapchains{0};      // alvos distintos vistos na fila
    bool truncated{false};  // estatísticas sobre um subconjunto retido
    bool series_reduced{false};
    bool cancelled{false};
};

struct FrameScanOptions {
    const std::atomic<bool>* cancel{nullptr};
    std::size_t keep_intervals{0}; // 0: limite padrão da comparação
    bool telemetry_only{false};
    bool keep_distribution{true};
    bool explicit_stream{false};
    const std::vector<FrameStreamInfo>* streams{nullptr};
};

struct FrameCompareRequest {
    std::string session_a;
    std::string session_b;
    FrameReplayScope stream_a{};
    FrameReplayScope stream_b{};
    std::uint64_t swapchain_a{0};
    std::uint64_t swapchain_b{0};
    std::int64_t a0{0};
    std::int64_t a1{0};
    std::int64_t b0{0};
    std::int64_t b1{0};
};

struct FrameCompareResult {
    bool ok{false};
    std::string error;
    FrameSideStats a;
    FrameSideStats b;
    std::vector<MetricPair> metrics;
    std::vector<ComparabilityItem> comparability;
    HistogramCompare histogram;
    std::vector<std::string> findings;
    std::vector<std::string> limitations;
    std::string method_version{kFrameCompareMethod};
    double cost_ms{0};
    bool mixed_semantics{false};
};

[[nodiscard]] FrameCompareResult compare_frame_sides(FrameSideStats a, FrameSideStats b);
[[nodiscard]] std::vector<MetricPair> compare_frame_metrics(const FrameSideStats& reference,
                                                           const FrameSideStats& side, double fps_target = 60);
[[nodiscard]] std::vector<EnvFact> comparison_facts(const FrameSideStats& side);
[[nodiscard]] std::vector<double> frametime_cdf_axis();
[[nodiscard]] FrameCompareResult compare_frame_sessions(const SessionStore& store,
                                                        const FrameCompareRequest& req,
                                                        const std::atomic<bool>* cancel = nullptr);
[[nodiscard]] FrameCompareResult demo_frame_compare(std::string_view scene);
[[nodiscard]] std::string frame_compare_json(const FrameCompareResult& r);
[[nodiscard]] std::string frame_compare_csv(const FrameCompareResult& r);
[[nodiscard]] bool export_frame_compare(const FrameCompareResult& r, const std::string& path,
                                        std::string_view format, bool overwrite, std::string& error);
[[nodiscard]] bool merge_declared_graphics(SessionStore& store, const std::string& session_id,
                                           const DeclaredGraphics& g, std::string& error);
[[nodiscard]] DeclaredGraphics declared_from_json(const std::string& json);
[[nodiscard]] std::vector<FrameStreamInfo> list_frame_streams(sqlite3* db, const std::string& session_id);
[[nodiscard]] std::vector<FrameStreamInfo> comparison_streams(sqlite3* db, const std::string& session_id,
                                                             std::string& error);
// Estatísticas de um lado (sessão, stream, intervalo). Usado pela comparação
// A/B e pelos resumos da Session Library: um só motor.
[[nodiscard]] FrameSideStats load_frame_side(const SessionStore& store, sqlite3* db, const SessionSummary& meta,
                                             const FrameReplayScope& want, std::uint64_t swapchain,
                                             std::int64_t t0, std::int64_t t1, std::string& error,
                                             const FrameScanOptions& options = {});
// Leitura do JSON plano de ambiente (pares texto/texto).
[[nodiscard]] std::vector<std::pair<std::string, std::string>> flat_json_fields(const std::string& json);
[[nodiscard]] DeclaredGraphics declared_for(const SessionStore& store, const std::string& session_id,
                                            const std::string& environment_json);

void fill_side_from_intervals(FrameSideStats& side, const std::vector<std::uint64_t>& intervals_ns,
                              std::int64_t losses);

} // namespace perflens::sessions
