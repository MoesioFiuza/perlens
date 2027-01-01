#pragma once

#include "CollectionStats.hpp"
#include "CollectorCapabilities.hpp"
#include "Hardware.hpp"
#include "MetricDescriptor.hpp"
#include "MetricSample.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace perflens::core {

struct ProcessRecord {
    std::int32_t pid{0};
    std::string name;
    std::string user;
    std::int32_t uid{-1};
    double cpu_percent{0.0};
    double memory_bytes{-1.0};
    std::string state;
    int threads{-1};
    double elapsed_seconds{-1.0};
    std::uint64_t starttime{0};
    std::int32_t ppid{-1};
    double cpu_time_seconds{-1.0};
    std::uint64_t minflt{0};
    std::uint64_t majflt{0};
    double read_bytes{-1.0};
    double write_bytes{-1.0};
    bool io_available{false};
    std::int64_t voluntary_switches{-1};
    std::int64_t involuntary_switches{-1};
    std::string cgroup;
    MetricStatus status{MetricStatus::Unavailable};
    bool cpu_available{false};
    bool minflt_available{false};
    bool majflt_available{false};
    bool metadata_reused{false};
    bool reused{false};
};

struct StorageDeviceView {
    std::string id;
    std::string name;
    std::string kind;
    std::string mount;
    std::string fstype;
    // Negative means no reading. A measured zero is valid, including an idle disk.
    double capacity_bytes{-1.0};
    double used_bytes{-1.0};
    double read_bytes_per_s{-1.0};
    double write_bytes_per_s{-1.0};
    double read_iops{-1.0};
    double write_iops{-1.0};
    double read_latency_ms{-1.0};
    double write_latency_ms{-1.0};
    double inflight{-1.0};
    double busy_ratio{-1.0};
    double busy_ratio_raw{-1.0};
    double queue_depth{-1.0};
    double temperature_c{-1.0};
    bool temperature_available{false};
    std::string model;
    MetricStatus status{MetricStatus::Unavailable};
    std::string unavailable_reason;
};

struct NetworkInterfaceView {
    std::string id;
    std::string name;
    std::string operstate;
    std::string kind;
    double rx_bytes_per_s{-1.0};
    double tx_bytes_per_s{-1.0};
    double rx_packets_per_s{-1.0};
    double tx_packets_per_s{-1.0};
    double rx_errors{-1.0};
    double tx_errors{-1.0};
    double rx_dropped{-1.0};
    double tx_dropped{-1.0};
    double speed_mbps{-1.0};
    int mtu{-1};
    double rx_errors_per_s{-1.0};
    double tx_errors_per_s{-1.0};
    double rx_dropped_per_s{-1.0};
    double tx_dropped_per_s{-1.0};
    MetricStatus status{MetricStatus::Unavailable};
    std::string unavailable_reason;
};

struct SensorView {
    std::string id;
    std::string label;
    std::string unit;
    std::string device;
    std::string origin;
    std::string hwmon;
    std::string controller;
    std::string kind;
    double value{0.0};
    double crit{0.0};
    bool has_crit{false};
    MetricStatus status{MetricStatus::Unavailable};
    std::string unavailable_reason;
};

struct TelemetrySnapshot {
    std::uint64_t sequence{0};
    std::chrono::steady_clock::time_point monotonic_ts{};
    std::chrono::system_clock::time_point wall_ts{};
    std::chrono::milliseconds interval{1000};
    CollectorCapabilities capabilities;
    HardwareTopology topology;
    std::vector<HardwareDevice> devices;
    std::unordered_map<std::string, MetricSample> samples;
    std::vector<MetricDescriptor> descriptors;
    std::vector<ProcessRecord> processes;
    std::vector<StorageDeviceView> storage;
    std::vector<NetworkInterfaceView> network;
    std::vector<SensorView> sensors;
    std::string collection_state{"idle"};
    std::string collection_detail;
    CollectionStats stats;
};

[[nodiscard]] inline const MetricSample* find_sample(const TelemetrySnapshot& snapshot,
                                                     const std::string& id) {
    const auto it = snapshot.samples.find(id);
    if (it == snapshot.samples.end()) {
        return nullptr;
    }
    return &it->second;
}

} // namespace perflens::core
