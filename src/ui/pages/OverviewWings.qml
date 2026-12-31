import QtQuick
import QtQuick.Layouts
import PerfLens

ColumnLayout {
    id: root
    property string side: "left"
    spacing: Theme.space8

    readonly property var cpu: telemetry.metrics["cpu.utilization"] || {}
    readonly property var gpu: telemetry.metrics["gpu.utilization"] || {}
    readonly property var ram: telemetry.metrics["memory.used_ratio"] || {}
    readonly property var vram: telemetry.metrics["vram.used_ratio"] || {}

    TelemetryChart {
        visible: root.side === "left"
        Layout.fillWidth: true
        Layout.preferredHeight: implicitHeight
        Layout.alignment: Qt.AlignTop
        compact: true
        title: "CPU"
        showReferences: true
        values: telemetry.series["cpu.utilization"] || []
        times: telemetry.seriesTimes["cpu.utilization"] || []
        available: root.cpu.available === true
        emptyReason: root.cpu.reason || I18n.unavailable
        stroke: Theme.seriesA
    }
    TelemetryChart {
        visible: root.side === "left"
        Layout.fillWidth: true
        Layout.preferredHeight: implicitHeight
        Layout.alignment: Qt.AlignTop
        compact: true
        title: "MEMÓRIA"
        showReferences: true
        values: telemetry.series["memory.used_ratio"] || []
        times: telemetry.seriesTimes["memory.used_ratio"] || []
        available: root.ram.available === true
        emptyReason: root.ram.reason || I18n.unavailable
        stroke: Theme.seriesC
    }
    BidirectionalChart {
        visible: root.side === "left"
        Layout.fillWidth: true
        Layout.preferredHeight: implicitHeight
        Layout.alignment: Qt.AlignTop
        compact: true
        title: "ARMAZENAMENTO"
        showReferences: true
        topLabel: I18n.read
        bottomLabel: I18n.write
        valuesTop: telemetry.series["storage.read_bytes_per_s"] || []
        valuesBottom: telemetry.series["storage.write_bytes_per_s"] || []
        times: telemetry.seriesTimes["storage.read_bytes_per_s"] || []
        timesBottom: telemetry.seriesTimes["storage.write_bytes_per_s"] || []
        available: !!(telemetry.metrics["storage.read_bytes_per_s"] && telemetry.metrics["storage.read_bytes_per_s"].available)
        emptyReason: (telemetry.metrics["storage.read_bytes_per_s"] && telemetry.metrics["storage.read_bytes_per_s"].reason) || I18n.unavailable
    }

    TelemetryChart {
        visible: root.side === "right"
        Layout.fillWidth: true
        Layout.preferredHeight: implicitHeight
        Layout.alignment: Qt.AlignTop
        compact: true
        title: "GPU"
        showReferences: true
        values: telemetry.series["gpu.utilization"] || []
        times: telemetry.seriesTimes["gpu.utilization"] || []
        available: root.gpu.available === true
        emptyReason: root.gpu.reason || I18n.unavailable
        stroke: Theme.seriesB
    }
    TelemetryChart {
        visible: root.side === "right"
        Layout.fillWidth: true
        Layout.preferredHeight: implicitHeight
        Layout.alignment: Qt.AlignTop
        compact: true
        title: "VRAM"
        showReferences: true
        values: telemetry.series["vram.used_ratio"] || []
        times: telemetry.seriesTimes["vram.used_ratio"] || []
        available: root.vram.available === true
        emptyReason: root.vram.reason || I18n.unavailable
        stroke: Theme.seriesD
    }
    BidirectionalChart {
        visible: root.side === "right"
        Layout.fillWidth: true
        Layout.preferredHeight: implicitHeight
        Layout.alignment: Qt.AlignTop
        compact: true
        title: "REDE"
        showReferences: true
        topLabel: I18n.download
        bottomLabel: I18n.upload
        valuesTop: telemetry.series["network.rx_bytes_per_s"] || []
        valuesBottom: telemetry.series["network.tx_bytes_per_s"] || []
        times: telemetry.seriesTimes["network.rx_bytes_per_s"] || []
        timesBottom: telemetry.seriesTimes["network.tx_bytes_per_s"] || []
        available: !!(telemetry.metrics["network.rx_bytes_per_s"] && telemetry.metrics["network.rx_bytes_per_s"].available)
        emptyReason: (telemetry.metrics["network.rx_bytes_per_s"] && telemetry.metrics["network.rx_bytes_per_s"].reason) || I18n.unavailable
    }
}
