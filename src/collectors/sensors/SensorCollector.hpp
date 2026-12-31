#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"

#include <chrono>
#include <string>
#include <vector>

namespace perflens::collectors {

class SensorCollector {
public:
    void collect(core::TelemetrySnapshot& snapshot);
    [[nodiscard]] int last_read_failures() const noexcept { return read_failures_; }

private:
    struct Channel {
        std::string input_path;
        std::string prefix;
        int index{0};
        std::string kind;
        std::string unit;
        double scale{1.0};
        std::string chip;
        std::string hwmon;
        std::string device;
        std::string controller;
        std::string origin;
        std::string label;
        bool has_crit{false};
        double crit{0};
    };

    void refresh_inventory();

    std::vector<Channel> channels_;
    int read_failures_{0};
    std::chrono::steady_clock::time_point inventory_ts_{};
};

} // namespace perflens::collectors
