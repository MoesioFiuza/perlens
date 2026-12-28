import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "02"
    title: I18n.processor

    PanelBody {
        anchors.fill: parent

        GridLayout {
            Layout.fillWidth: true
            columns: Format.panelColumns(width) >= 3 ? 4 : (width >= 720 ? 2 : 1)
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8

            MetricCard {
                label: I18n.utilization
                metric: telemetry.metrics["cpu.utilization"] || {}
            }
            MetricCard {
                label: I18n.frequency
                metric: telemetry.metrics["cpu.frequency"] || {}
            }
            MetricCard {
                label: I18n.load
                metric: telemetry.metrics["cpu.load.1"] || {}
                secondary: telemetry.logicalCpuCount + " CPUs lógicas"
            }
            MetricCard {
                label: I18n.loadLong
                metric: telemetry.metrics["cpu.load.5"] || {}
                secondary: {
                    const l15 = telemetry.metrics["cpu.load.15"]
                    return l15 && l15.available ? "15 min " + l15.display : ""
                }
            }
        }

        PanelSection {
            title: I18n.history
        }

        TelemetryChart {
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            title: "CPU"
            compact: true
            showReferences: true
            values: telemetry.series["cpu.utilization"] || []
            times: telemetry.seriesTimes["cpu.utilization"] || []
            available: !!(telemetry.metrics["cpu.utilization"] && telemetry.metrics["cpu.utilization"].available)
            emptyReason: (telemetry.metrics["cpu.utilization"] && telemetry.metrics["cpu.utilization"].reason) || I18n.unavailable
            stroke: Theme.seriesA
        }

        PanelSection {
            title: I18n.coreTopology
        }

        CoreTopologyGrid {
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            topology: telemetry.topology
            logicalCpus: telemetry.logicalCpus
        }

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 900 ? 4 : 2
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8
            MetricCard { label: "Tctl"; metric: telemetry.metrics["cpu.temperature.package"] || {} }
            MetricCard { label: "CCD 1"; metric: telemetry.metrics["cpu.temperature.ccd.1"] || {} }
            MetricCard { label: "Governor"; metric: telemetry.metrics["cpu.governor"] || {} }
            MetricCard { label: "EPP"; metric: telemetry.metrics["cpu.epp"] || {} }
            MetricCard { label: "PSI some"; metric: telemetry.metrics["cpu.pressure.some.avg10"] || {} }
            MetricCard { label: "Ctxt/s"; metric: telemetry.metrics["cpu.context_switches_per_s"] || {} }
            MetricCard { label: "IRQ/s"; metric: telemetry.metrics["cpu.interrupts_per_s"] || {} }
            MetricCard { label: "RAPL"; metric: telemetry.metrics["cpu.energy.package_watts"] || {} }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 800 ? 2 : 1
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8
            TelemetryChart {
                Layout.fillWidth: true
                compact: true
                title: I18n.temperature
                showReferences: true
                percentScale: false
                unit: "°C"
                values: telemetry.series["cpu.temperature.package"] || []
                times: telemetry.seriesTimes["cpu.temperature.package"] || []
                available: !!(telemetry.metrics["cpu.temperature.package"] && telemetry.metrics["cpu.temperature.package"].available)
                emptyReason: (telemetry.metrics["cpu.temperature.package"] && telemetry.metrics["cpu.temperature.package"].reason) || I18n.unavailable
                stroke: Theme.seriesB
            }
            TelemetryChart {
                Layout.fillWidth: true
                compact: true
                title: I18n.power
                showReferences: true
                percentScale: false
                unit: "W"
                values: telemetry.series["cpu.energy.package_watts"] || []
                times: telemetry.seriesTimes["cpu.energy.package_watts"] || []
                available: !!(telemetry.metrics["cpu.energy.package_watts"] && telemetry.metrics["cpu.energy.package_watts"].available)
                emptyReason: (telemetry.metrics["cpu.energy.package_watts"] && telemetry.metrics["cpu.energy.package_watts"].reason) || I18n.unavailable
                stroke: Theme.seriesC
            }
        }

        CollapsibleSection {
            title: I18n.cpuTimes
            GridLayout {
                Layout.fillWidth: true
                columns: width >= 900 ? 4 : 2
                columnSpacing: Theme.space8
                rowSpacing: Theme.space8
                Repeater {
                    model: [
                        "cpu.time.user", "cpu.time.nice", "cpu.time.system", "cpu.time.idle",
                        "cpu.time.iowait", "cpu.time.irq", "cpu.time.softirq", "cpu.time.steal",
                        "cpu.frequency.limit_min", "cpu.frequency.limit_max",
                        "cpu.frequency.observed_min", "cpu.frequency.observed_max",
                        "cpu.cache.l1d_bytes", "cpu.cache.l1i_bytes", "cpu.cache.l2_bytes", "cpu.cache.l3_bytes"
                    ]
                    SensorIndicator {
                        Layout.fillWidth: true
                        label: modelData
                        display: telemetry.metrics[modelData] && telemetry.metrics[modelData].display
                                 ? telemetry.metrics[modelData].display : "—"
                        unit: telemetry.metrics[modelData] && telemetry.metrics[modelData].unit
                              ? telemetry.metrics[modelData].unit : ""
                        available: !!(telemetry.metrics[modelData] && telemetry.metrics[modelData].available)
                        reason: telemetry.metrics[modelData] && telemetry.metrics[modelData].reason
                                ? telemetry.metrics[modelData].reason : "Indisponível"
                    }
                }
            }
        }

        PanelSection {
            title: I18n.logicalFrequency
        }

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 1100 ? 8 : (width >= 800 ? 6 : 4)
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8
            Repeater {
                model: telemetry.logicalCpus
                SensorIndicator {
                    Layout.fillWidth: true
                    label: "CPU " + modelData.index
                    display: modelData.frequency && modelData.frequency.display ? modelData.frequency.display : "—"
                    unit: "MHz"
                    available: !!(modelData.frequency && modelData.frequency.available)
                    reason: modelData.frequency && modelData.frequency.reason ? modelData.frequency.reason : "Indisponível"
                }
            }
        }

        DiagnosticNotes { categoryFilter: "cpu" }
    }
}
