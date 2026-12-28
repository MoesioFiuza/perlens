import QtQuick
import QtQuick.Layouts
import PerfLens

ColumnLayout {
    id: page
    spacing: Theme.space8

    readonly property var cpu: telemetry.metrics["cpu.utilization"] || {}
    readonly property var gpu: telemetry.metrics["gpu.utilization"] || {}
    readonly property var ram: telemetry.metrics["memory.used_ratio"] || {}
    readonly property var vram: telemetry.metrics["vram.used_ratio"] || {}

    Rectangle {
        visible: telemetry.demonstration
        Layout.fillWidth: true
        Layout.preferredHeight: 28
        color: Theme.surface
        border.color: Theme.accent
        Text {
            anchors.centerIn: parent
            text: I18n.demonstration
            color: Theme.accent
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            font.letterSpacing: 1.2
        }
    }

    Text {
        text: telemetry.hostname + "  ·  " + telemetry.kernel + "  ·  " + telemetry.uptime
              + "  ·  " + telemetry.intervalMs + " ms"
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: 11
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }

    DiagnosticsSection {
        Layout.fillWidth: true
    }

    TemporalAnalysis {
        Layout.fillWidth: true
    }

    Text {
        text: I18n.history
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        font.letterSpacing: 1.2
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }

    GridLayout {
        Layout.fillWidth: true
        columns: page.width >= 640 ? 2 : 1
        columnSpacing: Theme.space8
        rowSpacing: Theme.space8

        TelemetryChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 128
            compact: true
            title: "CPU"
            showReferences: true
            values: telemetry.series["cpu.utilization"] || []
            times: telemetry.seriesTimes["cpu.utilization"] || []
            available: page.cpu.available === true
            emptyReason: page.cpu.reason || I18n.unavailable
            stroke: Theme.seriesA
        }
        TelemetryChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 128
            compact: true
            title: "GPU"
            showReferences: true
            values: telemetry.series["gpu.utilization"] || []
            times: telemetry.seriesTimes["gpu.utilization"] || []
            available: page.gpu.available === true
            emptyReason: page.gpu.reason || I18n.unavailable
            stroke: Theme.seriesB
        }
        TelemetryChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 128
            compact: true
            title: "RAM"
            showReferences: true
            values: telemetry.series["memory.used_ratio"] || []
            times: telemetry.seriesTimes["memory.used_ratio"] || []
            available: page.ram.available === true
            emptyReason: page.ram.reason || I18n.unavailable
            stroke: Theme.seriesC
        }
        TelemetryChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 128
            compact: true
            title: "VRAM"
            showReferences: true
            values: telemetry.series["vram.used_ratio"] || []
            times: telemetry.seriesTimes["vram.used_ratio"] || []
            available: page.vram.available === true
            emptyReason: page.vram.reason || I18n.unavailable
            stroke: Theme.seriesD
        }
        BidirectionalChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            compact: true
            title: "ARMAZENAMENTO"
            showReferences: true
            topLabel: I18n.read
            bottomLabel: I18n.write
            valuesTop: telemetry.series["storage.read_bytes_per_s"] || []
            valuesBottom: telemetry.series["storage.write_bytes_per_s"] || []
            times: telemetry.seriesTimes["storage.read_bytes_per_s"] || []
            available: !!(telemetry.metrics["storage.read_bytes_per_s"] && telemetry.metrics["storage.read_bytes_per_s"].available)
            emptyReason: (telemetry.metrics["storage.read_bytes_per_s"] && telemetry.metrics["storage.read_bytes_per_s"].reason) || I18n.unavailable
        }
        BidirectionalChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            compact: true
            title: "REDE"
            showReferences: true
            topLabel: I18n.download
            bottomLabel: I18n.upload
            valuesTop: telemetry.series["network.rx_bytes_per_s"] || []
            valuesBottom: telemetry.series["network.tx_bytes_per_s"] || []
            times: telemetry.seriesTimes["network.rx_bytes_per_s"] || []
            available: !!(telemetry.metrics["network.rx_bytes_per_s"] && telemetry.metrics["network.tx_bytes_per_s"].available)
            emptyReason: (telemetry.metrics["network.rx_bytes_per_s"] && telemetry.metrics["network.rx_bytes_per_s"].reason) || I18n.unavailable
        }
    }

}
