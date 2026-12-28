import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "04"
    title: I18n.memory

    PanelBody {
        anchors.fill: parent

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 900 ? 3 : (width >= 560 ? 2 : 1)
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8

            MetricCard {
                label: I18n.ram
                metric: telemetry.metrics["memory.used_ratio"] || {}
                secondary: telemetry.metrics["memory.used_bytes"] && telemetry.metrics["memory.used_bytes"].available
                           ? telemetry.metrics["memory.used_bytes"].display + " " + I18n.inUse
                           : ""
            }
            MetricCard {
                label: I18n.available
                metric: telemetry.metrics["memory.available_bytes"] || {}
                secondary: telemetry.metrics["memory.total_bytes"] && telemetry.metrics["memory.total_bytes"].available
                           ? I18n.total + " " + telemetry.metrics["memory.total_bytes"].display
                           : ""
            }
            MetricCard {
                label: I18n.swap
                metric: telemetry.metrics["memory.swap_ratio"] || {}
                secondary: telemetry.metrics["memory.swap_used_bytes"] && telemetry.metrics["memory.swap_used_bytes"].available
                           ? telemetry.metrics["memory.swap_used_bytes"].display + " " + I18n.inUse
                           : ""
            }
        }

        PanelSection {
            title: I18n.distribution
        }

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 980 ? 4 : 2
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8
            Repeater {
                model: [
                    { k: I18n.free, id: "memory.free_bytes" },
                    { k: "Cache", id: "memory.cache_bytes" },
                    { k: "Buffers", id: "memory.buffers_bytes" },
                    { k: I18n.anonymous, id: "memory.anon_bytes" },
                    { k: I18n.shared, id: "memory.shared_bytes" },
                    { k: "Slab", id: "memory.slab_bytes" },
                    { k: "SReclaimable", id: "memory.sreclaimable_bytes" },
                    { k: "Dirty", id: "memory.dirty_bytes" },
                    { k: "Writeback", id: "memory.writeback_bytes" },
                    { k: "Swap in", id: "memory.swap_in_per_s" },
                    { k: "Swap out", id: "memory.swap_out_per_s" },
                    { k: "Minor faults", id: "memory.faults.min_per_s" },
                    { k: "Major faults", id: "memory.faults.maj_per_s" },
                    { k: "zram", id: "memory.zram.total_bytes" },
                    { k: "PSI full", id: "memory.pressure.full.avg10" }
                ]
                SensorIndicator {
                    Layout.fillWidth: true
                    label: modelData.k
                    display: {
                        const m = telemetry.metrics[modelData.id]
                        return m && m.available ? m.display : "—"
                    }
                    unit: {
                        const m = telemetry.metrics[modelData.id]
                        return m && m.unit ? m.unit : ""
                    }
                    available: !!(telemetry.metrics[modelData.id] && telemetry.metrics[modelData.id].available)
                    reason: telemetry.metrics[modelData.id] && telemetry.metrics[modelData.id].reason
                            ? telemetry.metrics[modelData.id].reason : "Indisponível"
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 920
            spacing: Theme.space8
            CapacityBar {
                Layout.fillWidth: true
                ratio: telemetry.metrics["memory.used_ratio"] && telemetry.metrics["memory.used_ratio"].available
                       ? telemetry.metrics["memory.used_ratio"].value / 100 : 0
                available: !!(telemetry.metrics["memory.used_ratio"] && telemetry.metrics["memory.used_ratio"].available)
                label: available ? "RAM  " + Format.metricText(telemetry.metrics["memory.used_ratio"]) + " %" : "RAM indisponível"
            }
            CapacityBar {
                Layout.fillWidth: true
                ratio: telemetry.metrics["memory.swap_ratio"] && telemetry.metrics["memory.swap_ratio"].available
                       ? telemetry.metrics["memory.swap_ratio"].value / 100 : 0
                available: !!(telemetry.metrics["memory.swap_ratio"] && telemetry.metrics["memory.swap_ratio"].available)
                label: available ? "Swap  " + Format.metricText(telemetry.metrics["memory.swap_ratio"]) + " %" : "Swap indisponível"
            }
        }

        PanelSection {
            title: I18n.history
        }

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 800 ? 2 : 1
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8
            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                compact: true
                title: I18n.ram
                showReferences: true
                values: telemetry.series["memory.used_ratio"] || []
                times: telemetry.seriesTimes["memory.used_ratio"] || []
                available: !!(telemetry.metrics["memory.used_ratio"] && telemetry.metrics["memory.used_ratio"].available)
                emptyReason: (telemetry.metrics["memory.used_ratio"] && telemetry.metrics["memory.used_ratio"].reason) || I18n.unavailable
                stroke: Theme.seriesC
            }
            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                compact: true
                title: I18n.swap
                showReferences: true
                values: telemetry.series["memory.swap_ratio"] || []
                times: telemetry.seriesTimes["memory.swap_ratio"] || []
                available: !!(telemetry.metrics["memory.swap_ratio"] && telemetry.metrics["memory.swap_ratio"].available)
                emptyReason: (telemetry.metrics["memory.swap_ratio"] && telemetry.metrics["memory.swap_ratio"].reason) || I18n.unavailable
                stroke: Theme.seriesB
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !!(telemetry.metrics["memory.pressure.some.avg10"] && telemetry.metrics["memory.pressure.some.avg10"].available)
            spacing: Theme.space16
            Text {
                text: "PSI some avg10"
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            Text {
                text: Format.metricText(telemetry.metrics["memory.pressure.some.avg10"]) + " %"
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: Theme.body
            }
        }

        DiagnosticNotes { categoryFilter: "memory" }
    }
}
