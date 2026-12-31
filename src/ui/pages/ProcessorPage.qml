pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    id: page
    indexLabel: "02"
    title: I18n.processor
    readonly property var metrics: telemetry.metrics

    // Os sensores Tccd têm numeração própria. Não indicam a qual núcleo pertencem.
    readonly property var ccdSensors: Object.keys(metrics)
        .filter(key => /^cpu\.temperature\.ccd\.\d+$/.test(key))
        .sort((a, b) => Number(a.split(".").pop()) - Number(b.split(".").pop()))

    PanelBody {
        anchors.fill: parent

        GeometricFrame {
            Layout.fillWidth: true
            stroke: Theme.contrast
            GridLayout {
                width: parent.width
                columns: width >= 560 ? 4 : 2
                columnSpacing: Theme.space8
                rowSpacing: Theme.space12
                Reading { primary: true; label: I18n.utilization; key: "cpu.utilization" }
                Reading {
                    primary: true
                    label: I18n.frequency
                    key: "cpu.frequency"
                    detail: telemetry.demonstration ? "" : qsTr("Média das CPUs lógicas com frequência disponível.")
                }
                Reading { primary: true; label: I18n.temperature; key: "cpu.temperature.package" }
                Reading { primary: true; label: I18n.power; key: "cpu.energy.package_watts" }
            }
        }

        CoreTopologyGrid {
            Layout.fillWidth: true
            topology: telemetry.topology
            metrics: page.metrics
            demonstration: telemetry.demonstration
            waiting: telemetry.collectionState === "idle" && !telemetry.collectionPaused
        }

        GridLayout {
            id: charts
            Layout.fillWidth: true
            columns: width >= 960 ? 3 : (width >= 580 ? 2 : 1)
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8
            History {
                Layout.columnSpan: charts.columns === 2 ? 2 : 1
                title: I18n.utilization
                key: "cpu.utilization"
                stroke: Theme.seriesA
            }
            History {
                title: I18n.temperature
                key: "cpu.temperature.package"
                percentScale: false
                unit: "°C"
                stroke: Theme.seriesB
            }
            History {
                title: I18n.power
                key: "cpu.energy.package_watts"
                percentScale: false
                unit: "W"
                stroke: Theme.seriesC
            }
        }

        GeometricFrame {
            Layout.fillWidth: true
            GridLayout {
                width: parent.width
                columns: width >= 570 ? 3 : 2
                columnSpacing: Theme.space12
                rowSpacing: Theme.space12
                Reading { label: qsTr("Carga média · 1 min"); key: "cpu.load.1" }
                Reading { label: qsTr("Carga média · 5 min"); key: "cpu.load.5" }
                Reading { label: qsTr("Carga média · 15 min"); key: "cpu.load.15" }
                Reading {
                    label: qsTr("Pressão da CPU · 10 s")
                    key: "cpu.pressure.some.avg10"
                    detail: qsTr("PSI: parcela do tempo com ao menos uma tarefa à espera de CPU.")
                }
                Reading { label: qsTr("Trocas de contexto"); key: "cpu.context_switches_per_s" }
                Reading { label: qsTr("Interrupções"); key: "cpu.interrupts_per_s" }
                Reading { label: qsTr("Política de frequência"); key: "cpu.governor" }
                Reading { label: qsTr("Preferência de energia"); key: "cpu.epp"; detail: qsTr("Energia e desempenho (EPP).") }
                Repeater {
                    model: Math.max(1, page.ccdSensors.length)
                    Reading {
                        required property int index
                        key: page.ccdSensors[index] || ""
                        label: key ? qsTr("Temperatura · CCD %1").arg(key.split(".").pop()) : qsTr("Temperatura dos CCDs")
                    }
                }
            }
        }

        CollapsibleSection {
            title: I18n.cpuTimes
            GeometricFrame {
                Layout.fillWidth: true
                GridLayout {
                    width: parent.width
                    columns: width >= 800 ? 4 : 2
                    columnSpacing: Theme.space12
                    rowSpacing: Theme.space12
                    Reading { label: qsTr("Usuário"); key: "cpu.time.user" }
                    Reading { label: qsTr("Usuário · baixa prioridade"); key: "cpu.time.nice" }
                    Reading { label: qsTr("Sistema"); key: "cpu.time.system" }
                    Reading { label: qsTr("Ocioso"); key: "cpu.time.idle" }
                    Reading { label: qsTr("Espera por E/S"); key: "cpu.time.iowait" }
                    Reading { label: qsTr("Interrupções de hardware"); key: "cpu.time.irq" }
                    Reading { label: qsTr("Interrupções de software"); key: "cpu.time.softirq" }
                    Reading { label: qsTr("Espera pelo hipervisor"); key: "cpu.time.steal" }
                    Reading { label: qsTr("Frequência mínima definida"); key: "cpu.frequency.limit_min" }
                    Reading { label: qsTr("Frequência máxima definida"); key: "cpu.frequency.limit_max" }
                    Reading { label: qsTr("Mínima observada"); key: "cpu.frequency.observed_min" }
                    Reading { label: qsTr("Máxima observada"); key: "cpu.frequency.observed_max" }
                    Reading { label: qsTr("Cache L1 · dados"); key: "cpu.cache.l1d_bytes" }
                    Reading { label: qsTr("Cache L1 · instruções"); key: "cpu.cache.l1i_bytes" }
                    Reading { label: qsTr("Cache L2"); key: "cpu.cache.l2_bytes" }
                    Reading { label: qsTr("Cache L3"); key: "cpu.cache.l3_bytes" }
                }
            }
        }

        DiagnosticNotes { categoryFilter: "cpu" }
    }

    component History: TelemetryChart {
        required property string key
        readonly property var metric: telemetry.metrics[key]
        Layout.fillWidth: true
        Layout.fillHeight: true
        compact: true
        showReferences: true
        values: telemetry.series[key] || []
        times: telemetry.seriesTimes[key] || []
        available: Format.metricAvailable(metric)
        emptyReason: (metric && metric.reason) || I18n.unavailable
    }

    component Reading: ColumnLayout {
        id: reading
        required property string label
        required property string key
        property bool primary: false
        property string detail: ""
        readonly property var metric: telemetry.metrics[key]
        readonly property bool available: Format.metricAvailable(metric)
        readonly property bool denied: !!metric && metric.status === "permission-denied"
        readonly property bool failed: !!metric && metric.status === "error"
        readonly property string status: denied ? I18n.accessDenied : failed ? qsTr("Falha na leitura") : ""
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        spacing: Theme.space4

        HoverHandler { id: readingHover }
        ToolTip.visible: readingHover.hovered
        ToolTip.text: {
            const source = metric && metric.source
            const reason = !available && ((metric && metric.reason) || I18n.unavailable)
            return [detail, reason, source].filter(Boolean).join(" · ")
        }

        Text {
            Layout.fillWidth: true
            text: reading.label
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            horizontalAlignment: reading.primary ? Text.AlignHCenter : Text.AlignLeft
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            Layout.minimumHeight: reading.primary ? Theme.space32 : 0
            verticalAlignment: Text.AlignVCenter
            text: {
                if (!reading.available)
                    return reading.status ? "— " + reading.status : "—"
                // O valor bruto de cache é em bytes; GiB arredondaria L1/L2 a zero.
                if (reading.key.startsWith("cpu.cache."))
                    return Format.bytes(reading.metric.value)
                return Format.metricText(reading.metric) + (reading.metric.unit ? " " + reading.metric.unit : "")
            }
            color: reading.denied ? Theme.warning : reading.failed ? Theme.error
                   : reading.available ? Theme.text : Theme.unavailable
            font.family: Theme.fontMono
            font.pixelSize: reading.status ? Theme.meta : (reading.primary ? 24 : Theme.body)
            font.weight: Font.Medium
            horizontalAlignment: reading.primary ? Text.AlignHCenter : Text.AlignLeft
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.name: reading.label + ": " + text
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: reading.primary ? 2 : Theme.hairline
            color: reading.primary && reading.available ? Theme.accent : Theme.grid
        }
    }
}
