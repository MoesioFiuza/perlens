#pragma once

#include "JsonMini.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace perflens::scripting {

inline constexpr int kProtocolVersion = 1;
inline constexpr std::uint32_t kIpcMagic = 0x31574C50; // PLW1
inline constexpr std::size_t kMaxMessageBytes = 256 * 1024;
inline constexpr int kMaxMetricsOut = 8;
inline constexpr int kMaxDiagnosticsOut = 4;
inline constexpr int kMaxEvidenceMetrics = 192;
inline constexpr int kMaxCorrelations = 8;

struct PackedMetric {
    std::string id;
    std::string unit;
    std::string status;
    std::string freshness;
    std::string reason;
    std::string entity;
    bool available{false};
    double value{0};
    std::int64_t timestamp_ns{0};
    std::string source;
};

struct PackedStat {
    std::string metric_id;
    int n{0};
    bool sufficient{false};
    double mean{0};
    double median{0};
    double ewma{0};
    double min{0};
    double max{0};
    bool p95_valid{false};
    double p95{0};
};

struct PackedEvent {
    std::string type;
    std::string metric;
    bool active{false};
    double observed{0};
};

struct PackedStorage {
    std::string id;
    std::optional<double> read_iops;
    std::optional<double> write_iops;
    std::optional<double> queue_depth;
    std::optional<double> busy_percent;
    std::optional<double> busy_percent_raw;
    std::optional<double> read_latency_ms;
};

struct PackedCorrelation {
    std::string metric_a;
    std::string metric_b;
    double pearson{0};
    double spearman{0};
    int lag_steps{0};
    int pairs{0};
    int window_seconds{0};
    bool valid{false};
    std::string reason;
    std::string limitation;
};

struct PackedProcess {
    std::int32_t pid{0};
    std::string name;
    std::optional<double> cpu;
    std::optional<double> memory;
};

struct PackedDiag {
    std::string title;
    std::string observation;
    std::string hypothesis;
    std::string limitations;
    std::string entity;
    std::string state;
    std::vector<std::string> evidence;
};

struct PackedDerived {
    std::string id;
    std::string name;
    std::string unit;
    std::string entity;
    double value{0};
    std::int64_t timestamp_ns{0};
    std::string availability;
};

struct IpcRequest {
    int version{kProtocolVersion};
    std::string id;
    std::string op; // validate | eval
    std::string script_id;
    std::string source;
    std::string code;
    std::int64_t as_of_ns{0};
    std::vector<PackedMetric> metrics;
    std::vector<PackedStat> stats;
    std::vector<PackedEvent> events;
    std::vector<PackedStorage> storage;
    std::vector<PackedProcess> processes;
    std::vector<PackedCorrelation> correlations;
    std::string origin;
    std::string session;
};

struct IpcResponse {
    int version{kProtocolVersion};
    std::string id;
    bool ok{false};
    std::string error;
    int line{0};
    double ms{0};
    std::size_t lua_bytes{0};
    int instructions{0};
    bool timeout{false};
    bool isolated{true};
    std::vector<PackedDiag> diagnostics;
    std::vector<PackedDerived> metrics;
    std::vector<std::string> warnings;
};

[[nodiscard]] std::string encode_request(const IpcRequest& req);
[[nodiscard]] std::string encode_response(const IpcResponse& res);
[[nodiscard]] std::optional<IpcRequest> decode_request(std::string_view payload);
[[nodiscard]] std::optional<IpcResponse> decode_response(std::string_view payload);

[[nodiscard]] bool write_frame(int fd, std::string_view payload);
[[nodiscard]] std::optional<std::string> read_frame(int fd, int timeout_ms, bool* timed_out);

// No host, envio e resposta compartilham o mesmo prazo absoluto.
using IpcDeadline = std::chrono::steady_clock::time_point;
[[nodiscard]] bool send_frame_until(int socket, std::string_view payload, IpcDeadline deadline,
                                    std::stop_token stop, bool* timed_out);
[[nodiscard]] std::optional<std::string> read_frame_until(int fd, IpcDeadline deadline,
                                                          std::stop_token stop, bool* timed_out);

} // namespace perflens::scripting
