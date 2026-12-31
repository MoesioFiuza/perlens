import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "04"
    title: I18n.memory

    component Reading: RowLayout {
        id: reading
        required property string label
        required property string key
        property string detail: ""
        property string unit: metric && metric.unit || ""
        readonly property var metric: telemetry.metrics["memory." + key]
        readonly property bool present: Format.metricAvailable(metric)
        Layout.fillWidth: true
        spacing: Theme.space8
        Text {
            Layout.fillWidth: true
            text: reading.label
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            wrapMode: Text.WordWrap
        }
        Text {
            text: !reading.present ? "—" : reading.key.endsWith("_bytes") ? Format.bytes(reading.metric.value)
                  : reading.metric.display + " " + reading.unit
            color: reading.present ? Theme.text : Theme.unavailable
            font.family: Theme.fontMono
            font.pixelSize: Theme.body
            Accessible.name: reading.label + ": " + text
        }
        HoverHandler { id: hover }
        ToolTip.visible: hover.hovered && ToolTip.text.length > 0
        ToolTip.text: present ? detail : (metric && metric.reason) || I18n.unavailable
    }

    component Capacity: GeometricFrame {
        id: capacity
        property bool swap: false
        readonly property var usage: telemetry.metrics[swap ? "memory.swap_ratio" : "memory.used_ratio"]
        readonly property var total: telemetry.metrics[swap ? "memory.swap_total_bytes" : "memory.total_bytes"]
        readonly property var availableRam: telemetry.metrics["memory.available_bytes"]
        readonly property bool absent: swap && Format.metricAvailable(total) && total.value === 0
        readonly property bool estimated: !swap && Format.metricAvailable(usage)
                                          && !!availableRam && availableRam.status === "unsupported"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1
        ColumnLayout {
            width: parent.width
            spacing: Theme.space8
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: capacity.swap ? I18n.swap : I18n.ram
                    color: Theme.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: Theme.subtitle
                    font.weight: Font.DemiBold
                    font.capitalization: Font.AllUppercase
                }
                Text {
                    text: capacity.absent ? qsTr("Sem swap")
                          : Format.metricAvailable(capacity.usage) ? (capacity.estimated ? "≈ " : "") + capacity.usage.display + " %" : "—"
                    color: Format.metricAvailable(capacity.usage) ? Theme.text : Theme.unavailable
                    font.family: Theme.fontMono
                    font.pixelSize: capacity.absent ? Theme.body : 24
                    HoverHandler { id: hover }
                    ToolTip.visible: hover.hovered && ToolTip.text.length > 0
                    ToolTip.text: capacity.estimated ? qsTr("Estimativa com memória livre, buffers e cache.")
                                  : (capacity.usage && capacity.usage.reason) || ""
                }
            }
            CapacityBar {
                Layout.fillWidth: true
                available: Format.metricAvailable(capacity.usage)
                ratio: available ? capacity.usage.value / 100 : 0
            }
            Reading {
                label: capacity.estimated ? qsTr("Uso estimado") : I18n.inUse
                key: capacity.swap ? "swap_used_bytes" : "used_bytes"
            }
            Reading { label: I18n.total; key: capacity.swap ? "swap_total_bytes" : "total_bytes" }
            Reading {
                label: capacity.swap ? qsTr("Capacidade da zram") : I18n.available
                key: capacity.swap ? "zram.total_bytes" : "available_bytes"
                detail: capacity.swap ? qsTr("Capacidade lógica. Pode fazer parte da swap.")
                                      : qsTr("Estimativa do kernel para uso sem paginação em swap.")
            }
        }
    }

    component Section: ColumnLayout {
        id: section
        required property string heading
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        spacing: Theme.space8
        PanelSection { title: section.heading }
        Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
    }

    PanelBody {
        anchors.fill: parent

        GridLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 1080
            Layout.alignment: Qt.AlignHCenter
            columns: width >= 570 ? 2 : 1
            columnSpacing: Theme.space24
            rowSpacing: Theme.space16
            Capacity {}
            Capacity { swap: true }
            Section {
                heading: qsTr("Páginas de memória")
                Reading { label: I18n.free; key: "free_bytes"; detail: qsTr("RAM sem uso, sem incluir cache recuperável.") }
                Reading { label: I18n.anonymous; key: "anon_bytes" }
                Reading { label: I18n.shared; key: "shared_bytes"; detail: qsTr("Também pode entrar na contagem de cache.") }
                Reading { label: qsTr("A gravar"); key: "dirty_bytes" }
                Reading { label: qsTr("Em gravação"); key: "writeback_bytes" }
            }
            Section {
                heading: qsTr("Cache e buffers")
                Reading { label: qsTr("Cache de páginas"); key: "cache_bytes" }
                Reading { label: qsTr("Buffers"); key: "buffers_bytes" }
                Reading { label: qsTr("Slab"); key: "slab_bytes" }
                Reading { label: qsTr("Slab recuperável"); key: "sreclaimable_bytes" }
                Reading { label: qsTr("Slab não recuperável"); key: "sunreclaim_bytes" }
            }
            Section {
                heading: qsTr("Paginação")
                Reading { label: qsTr("Entrada de swap"); key: "swap_in_per_s"; unit: qsTr("pág/s") }
                Reading { label: qsTr("Saída de swap"); key: "swap_out_per_s"; unit: qsTr("pág/s") }
                Reading { label: qsTr("Falhas de página"); key: "faults.min_per_s" }
                Reading { label: qsTr("Falhas com E/S"); key: "faults.maj_per_s" }
            }
            Section {
                heading: qsTr("Pressão de memória · 10 s")
                Reading { label: qsTr("Alguma tarefa em espera"); key: "pressure.some.avg10" }
                Reading { label: qsTr("Todas em espera"); key: "pressure.full.avg10" }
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

        DiagnosticNotes { categoryFilter: "memory" }
    }
}
