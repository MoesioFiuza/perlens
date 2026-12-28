#pragma once

#include "core/telemetry/ITelemetryProvider.hpp"

#include <chrono>

namespace perflens::collectors {

class UnavailableProvider final : public core::ITelemetryProvider {
public:
    [[nodiscard]] std::string_view id() const noexcept override { return "unavailable"; }

    [[nodiscard]] core::CollectorCapabilities capabilities() const override {
        core::CollectorCapabilities caps;
        caps.provider_id = "unavailable";
        caps.provider_label = "Coleta indisponível";
        caps.demonstration = false;
        caps.read_only = true;
        caps.requires_privileges = false;
        caps.unimplemented_groups = {"cpu", "gpu", "memory", "storage", "network", "processes", "sensors"};
        return caps;
    }

    [[nodiscard]] core::TelemetrySnapshot collect() override {
        using clock = std::chrono::steady_clock;
        core::TelemetrySnapshot snapshot;
        snapshot.monotonic_ts = clock::now();
        snapshot.wall_ts = std::chrono::system_clock::now();
        snapshot.capabilities = capabilities();
        snapshot.collection_state = "not-implemented";
        snapshot.collection_detail = "Coleta indisponível";
        snapshot.topology.root.id = "machine";
        snapshot.topology.root.kind = core::TopologyKind::Machine;
        snapshot.topology.root.label = "Máquina";

        const auto make = [&](std::string id, std::string unit, std::string source) {
            core::MetricSample sample;
            sample.id = std::move(id);
            sample.unit = std::move(unit);
            sample.source = std::move(source);
            sample.status = core::MetricStatus::Unavailable;
            sample.unavailable_reason = "Coleta indisponível";
            sample.monotonic_ts = snapshot.monotonic_ts;
            sample.wall_ts = snapshot.wall_ts;
            snapshot.samples.emplace(sample.id, sample);
        };

        make("cpu.utilization", "%", "collector.cpu");
        make("cpu.frequency", "MHz", "collector.cpu");
        make("gpu.utilization", "%", "collector.gpu");
        make("gpu.temperature", "°C", "collector.gpu");
        make("gpu.power", "W", "collector.gpu");
        make("memory.used_ratio", "%", "collector.memory");
        make("memory.used_bytes", "B", "collector.memory");
        make("memory.swap_ratio", "%", "collector.memory");
        make("vram.used_ratio", "%", "collector.gpu");
        make("vram.used_bytes", "B", "collector.gpu");
        make("storage.read_bytes_per_s", "B/s", "collector.storage");
        make("storage.write_bytes_per_s", "B/s", "collector.storage");
        make("network.rx_bytes_per_s", "B/s", "collector.network");
        make("network.tx_bytes_per_s", "B/s", "collector.network");

        return snapshot;
    }
};

} // namespace perflens::collectors
