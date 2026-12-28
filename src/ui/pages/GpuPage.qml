import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "03"
    title: I18n.gpu

    readonly property var gpuDevices: {
        const out = []
        const list = telemetry.devices || []
        for (let i = 0; i < list.length; ++i)
            if (list[i].kind === "gpu")
                out.push(list[i])
        return out
    }

    PanelBody {
        anchors.fill: parent

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space12
            Layout.alignment: Qt.AlignTop

            ConcentricIndicator {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 96
                Layout.preferredHeight: 96
                Layout.maximumWidth: 96
                value: telemetry.metrics["gpu.utilization"] && telemetry.metrics["gpu.utilization"].available
                       ? telemetry.metrics["gpu.utilization"].value : 0
                available: !!(telemetry.metrics["gpu.utilization"] && telemetry.metrics["gpu.utilization"].available)
            }

            GridLayout {
                Layout.fillWidth: true
                columns: Format.panelColumns(width) >= 3 ? 3 : 2
                columnSpacing: Theme.space8
                rowSpacing: Theme.space8

                MetricCard {
                    label: I18n.utilization
                    metric: telemetry.metrics["gpu.utilization"] || {}
                }
                MetricCard {
                    label: I18n.temperature
                    metric: telemetry.metrics["gpu.temperature"] || {}
                    secondary: {
                        const j = telemetry.metrics["gpu.temperature.junction"]
                        return j && j.available ? "Junção " + j.display + " °C" : ""
                    }
                }
                MetricCard {
                    label: I18n.power
                    metric: telemetry.metrics["gpu.power"] || {}
                    secondary: telemetry.metrics["gpu.power.limit"] && telemetry.metrics["gpu.power.limit"].available
                               ? "Limite " + telemetry.metrics["gpu.power.limit"].display + " W" : ""
                }
                MetricCard {
                    label: "GTT"
                    metric: telemetry.metrics["gtt.used_ratio"] || {}
                }
                MetricCard {
                    label: "PCIe"
                    metric: telemetry.metrics["gpu.pcie.width"] || {}
                    secondary: {
                        const s = telemetry.metrics["gpu.pcie.speed"]
                        return s && s.available ? s.display + " " + s.unit : (s && s.reason ? s.reason : "")
                    }
                }
                MetricCard {
                    label: "VRAM"
                    metric: telemetry.metrics["vram.used_ratio"] || {}
                    secondary: telemetry.metrics["vram.used_bytes"] && telemetry.metrics["vram.used_bytes"].available
                               ? telemetry.metrics["vram.used_bytes"].display + " " + telemetry.metrics["vram.used_bytes"].unit
                               : ""
                }
                MetricCard {
                    label: "Frequência"
                    metric: telemetry.metrics["gpu.frequency"] || {}
                    secondary: telemetry.metrics["gpu.memory_frequency"] && telemetry.metrics["gpu.memory_frequency"].available
                               ? "Mem " + telemetry.metrics["gpu.memory_frequency"].display + " MHz"
                               : ""
                }
                MetricCard {
                    label: "Ventoinha"
                    metric: telemetry.metrics["gpu.fan_rpm"] || {}
                }
            }
        }

        PanelSection {
            title: I18n.history
        }

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 900 ? 2 : 1
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8

            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                compact: true
                title: I18n.utilization
                showReferences: true
                values: telemetry.series["gpu.utilization"] || []
                times: telemetry.seriesTimes["gpu.utilization"] || []
                available: !!(telemetry.metrics["gpu.utilization"] && telemetry.metrics["gpu.utilization"].available)
                emptyReason: (telemetry.metrics["gpu.utilization"] && telemetry.metrics["gpu.utilization"].reason) || I18n.unavailable
                stroke: Theme.seriesA
            }
            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                compact: true
                title: "VRAM"
                showReferences: true
                values: telemetry.series["vram.used_ratio"] || []
                times: telemetry.seriesTimes["vram.used_ratio"] || []
                available: !!(telemetry.metrics["vram.used_ratio"] && telemetry.metrics["vram.used_ratio"].available)
                emptyReason: (telemetry.metrics["vram.used_ratio"] && telemetry.metrics["vram.used_ratio"].reason) || I18n.unavailable
                stroke: Theme.seriesD
            }
            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                compact: true
                title: I18n.temperature
                showReferences: true
                percentScale: false
                unit: "°C"
                values: telemetry.series["gpu.temperature"] || []
                times: telemetry.seriesTimes["gpu.temperature"] || []
                available: !!(telemetry.metrics["gpu.temperature"] && telemetry.metrics["gpu.temperature"].available)
                emptyReason: (telemetry.metrics["gpu.temperature"] && telemetry.metrics["gpu.temperature"].reason) || I18n.unavailable
                stroke: Theme.seriesB
            }
            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                compact: true
                title: I18n.power
                showReferences: true
                percentScale: false
                unit: "W"
                values: telemetry.series["gpu.power"] || []
                times: telemetry.seriesTimes["gpu.power"] || []
                available: !!(telemetry.metrics["gpu.power"] && telemetry.metrics["gpu.power"].available)
                emptyReason: (telemetry.metrics["gpu.power"] && telemetry.metrics["gpu.power"].reason) || I18n.unavailable
                stroke: Theme.seriesC
            }
        }

        PanelSection {
            title: I18n.device
        }

        Repeater {
            model: gpuDevices
            GeometricFrame {
                Layout.fillWidth: true
                Layout.maximumWidth: 720
                Column {
                    width: parent.width
                    spacing: 4
                    Text {
                        text: modelData.name
                        color: Theme.text
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.body
                    }
                    Text {
                        text: [modelData.vendor, modelData.driver, modelData.notes].filter(s => s && s.length).join(" · ")
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.meta
                        wrapMode: Text.WordWrap
                        width: parent.width
                    }
                }
            }
        }

        DiagnosticNotes { categoryFilter: "gpu" }
    }
}
