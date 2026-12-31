import QtQuick
import QtQuick.Controls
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

    component Reading: ColumnLayout {
        id: reading
        required property string label
        required property string key
        property bool primary: false
        property bool bytes: false
        readonly property var metric: telemetry.metrics[key]
        readonly property bool present: Format.metricAvailable(metric)
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        spacing: Theme.space4
        Text {
            Layout.fillWidth: true
            text: reading.label
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            text: !reading.present ? "—" : reading.bytes ? Format.bytes(reading.metric.value)
                  : reading.metric.display + (reading.metric.unit ? " " + reading.metric.unit : "")
            textFormat: Text.PlainText
            color: reading.present ? Theme.text : Theme.unavailable
            font.family: Theme.fontMono
            font.pixelSize: reading.primary ? 24 : Theme.body
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            Accessible.name: reading.label + ": " + text
        }
        HoverHandler { id: hover }
        ToolTip.visible: hover.hovered && !present
        ToolTip.text: (metric && metric.reason) || I18n.unavailable
    }

    PanelBody {
        anchors.fill: parent

        GeometricFrame {
            Layout.fillWidth: true
            Layout.maximumWidth: 1080
            Layout.alignment: Qt.AlignHCenter

            ColumnLayout {
                width: parent.width
                spacing: Theme.space12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space12
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        spacing: Theme.space12
                        Reading { label: I18n.temperature; key: "gpu.temperature"; primary: true }
                        Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
                        Reading { label: qsTr("Hotspot"); key: "gpu.temperature.junction"; primary: true }
                    }
                    ConcentricIndicator {
                        utilization: telemetry.metrics["gpu.utilization"]
                        vram: telemetry.metrics["vram.used_ratio"]
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        spacing: Theme.space12
                        Reading { label: I18n.power; key: "gpu.power"; primary: true }
                        Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
                        Reading { label: qsTr("Limite de potência"); key: "gpu.power.limit"; primary: true }
                    }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
                GridLayout {
                    Layout.fillWidth: true
                    columns: width >= 524 ? 4 : 2
                    columnSpacing: Theme.space8
                    rowSpacing: Theme.space12
                    Reading { label: qsTr("VRAM em uso"); key: "vram.used_bytes"; bytes: true }
                    Reading { label: qsTr("VRAM total"); key: "vram.total_bytes"; bytes: true }
                    Reading { label: qsTr("Uso de GTT"); key: "gtt.used_ratio" }
                    Reading { label: qsTr("Ventoinha"); key: "gpu.fan_rpm" }
                    Reading { label: qsTr("Frequência da GPU"); key: "gpu.frequency" }
                    Reading { label: qsTr("Frequência da VRAM"); key: "gpu.memory_frequency" }
                    Reading { label: qsTr("Largura PCIe"); key: "gpu.pcie.width" }
                    Reading { label: qsTr("Taxa PCIe por via"); key: "gpu.pcie.speed" }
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
            visible: gpuDevices.length > 0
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
                        width: parent.width
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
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
