pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

ColumnLayout {
    id: root
    required property var topology
    required property var metrics
    required property bool demonstration
    property bool waiting: false
    spacing: Theme.space8

    // logicalCpus também contém o fallback cpu.core.*. No Live, essas chaves
    // duplicam CPUs lógicas; na Demo, medem núcleos, não suas threads.
    readonly property var inventory: {
        const groups = []
        const mapped = {}
        const logical = {}
        const cores = {}
        let coreCount = 0
        for (const key of Object.keys(root.metrics)) {
            const match = /^cpu\.(logical|core)\.(\d+)\.(utilization|frequency)$/.exec(key)
            if (match)
                (match[1] === "logical" ? logical : cores)[match[2]] = true
        }
        const byCore = root.demonstration && !Object.keys(logical).length && Object.keys(cores).length > 0

        function visit(nodes, path) {
            const cells = []
            for (const node of nodes) {
                if (node.kind === "core") {
                    const ids = (node.children || []).filter(t => t.kind === "thread" && t.index >= 0)
                                                     .map(t => t.index)
                    ids.forEach(id => { mapped[id] = true })
                    cells.push({ label: node.label, index: node.index, threads: ids })
                    ++coreCount
                } else {
                    const group = ["package", "die", "ccd"].includes(node.kind)
                    visit(node.children || [], group ? path.concat(node.label) : path)
                }
            }
            if (cells.length)
                groups.push({ label: path.join(" · "), cells: cells, physical: true })
        }
        visit(root.topology || [], [])

        // Inclui CPUs com apenas frequência e leituras sem associação física.
        const orphanIds = Object.keys(logical).map(Number).filter(id => !mapped[id])
        const fallback = byCore && !coreCount ? Object.keys(cores).map(Number) : orphanIds
        if (fallback.length) {
            const cells = fallback.sort((a, b) => a - b).map(id => ({
                label: byCore ? qsTr("Núcleo %1").arg(id) : qsTr("CPU %1").arg(id),
                index: id, threads: byCore ? [] : [id]
            }))
            groups.push({ label: coreCount ? qsTr("CPUs sem núcleo identificado") : I18n.topologyMissing,
                          cells: cells, physical: false })
        }
        return { groups: groups, byCore: byCore, cores: coreCount,
                 threads: Object.keys(mapped).length + orphanIds.length }
    }

    function countOf(key, detected) {
        const metric = root.metrics[key]
        if (metric)
            return Format.metricAvailable(metric) ? Format.number(metric.value, 0) : "—"
        return detected ? Format.number(detected, 0) : "—"
    }

    function columnCount(count) {
        const fit = Math.floor((root.width + Theme.space8) / (248 + Theme.space8))
        const limit = Math.max(1, Math.min(count, fit))
        // Prefira linhas completas; uma última linha parcial fica centralizada.
        for (let n = limit; n >= Math.max(2, Math.ceil(limit / 2)); --n) {
            if (count % n === 0)
                return n
        }
        return limit
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space12
        Text {
            text: qsTr("Núcleos: %1  ·  CPUs lógicas: %2")
                  .arg(root.countOf("cpu.core.count", root.inventory.cores))
                  .arg(root.countOf("cpu.logical.count", root.inventory.threads))
            color: Theme.text
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
        AxialDivider { Layout.fillWidth: true; diamond: false }
        Text {
            visible: root.inventory.groups.length > 0
            Layout.maximumWidth: root.width * 0.5
            horizontalAlignment: Text.AlignRight
            wrapMode: Text.WordWrap
            text: root.inventory.byCore ? qsTr("Demo · Utilização e frequência por núcleo")
                                        : qsTr("Utilização e frequência por CPU lógica")
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
        }
    }

    GeometricEmptyState {
        visible: !root.inventory.groups.length
        Layout.fillWidth: true
        title: root.waiting ? I18n.waitingSample : I18n.topologyMissing
    }

    // Modelos numéricos mantêm os módulos vivos entre amostras.
    Repeater {
        model: root.inventory.groups.length
        Column {
            id: group
            required property int index
            readonly property var dataGroup: root.inventory.groups[index]
            readonly property var cells: dataGroup ? dataGroup.cells : []
            readonly property int columns: root.columnCount(cells.length)
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            spacing: Theme.space8

            RowLayout {
                width: group.width
                visible: groupTitle.text.length > 0
                spacing: Theme.space12
                AxialDivider { Layout.fillWidth: true }
                Text {
                    id: groupTitle
                    text: group.dataGroup ? group.dataGroup.label : ""
                    color: Theme.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: Theme.subtitle
                    font.weight: Font.DemiBold
                    font.capitalization: Font.AllUppercase
                }
                AxialDivider { Layout.fillWidth: true }
            }

            Repeater {
                model: Math.ceil(group.cells.length / group.columns)
                RowLayout {
                    id: line
                    required property int index
                    readonly property int first: index * group.columns
                    readonly property int size: Math.max(0, Math.min(group.columns, group.cells.length - first))
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: Theme.space8
                    width: Math.max(0, (group.width + spacing) * size / group.columns - spacing)

                    Repeater {
                        model: line.size
                        CoreModule {
                            required property int index
                            core: group.cells[line.first + index]
                            physical: !!group.dataGroup && group.dataGroup.physical
                            metrics: root.metrics
                            byCore: root.inventory.byCore
                        }
                    }
                }
            }
        }
    }

    component CoreModule: GeometricPanel {
        id: cell
        required property var core
        required property bool physical
        required property var metrics
        required property bool byCore
        readonly property var threads: core ? core.threads : []
        readonly property var peak: {
            if (threads.length < 2 || byCore)
                return null
            let highest = null
            for (const id of threads) {
                const u = metrics["cpu.logical." + id + ".utilization"]
                if (!Format.metricAvailable(u))
                    return null
                if (!highest || u.value > highest.value)
                    highest = u
            }
            return highest
        }
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1
        implicitHeight: contents.implicitHeight + 2 * padding
        padding: Theme.space8

        ColumnLayout {
            id: contents
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            spacing: Theme.space4
            RowLayout {
                Layout.fillWidth: true
                visible: cell.physical
                Text {
                    Layout.fillWidth: true
                    text: cell.core ? cell.core.label : ""
                    color: Theme.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: Theme.subtitle
                    font.weight: Font.DemiBold
                    font.capitalization: Font.AllUppercase
                }
                Text {
                    visible: cell.threads.length > 1
                    text: cell.byCore ? "SMT" : qsTr("SMT · Máx. %1").arg(cell.peak
                          ? cell.peak.display + " " + cell.peak.unit : "—")
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                    HoverHandler { id: peakHover }
                    ToolTip.visible: peakHover.hovered && !cell.byCore
                    ToolTip.text: qsTr("Maior utilização entre as threads deste núcleo.")
                }
            }
            Text {
                Layout.fillWidth: true
                visible: cell.physical && (cell.byCore || !cell.threads.length)
                text: cell.threads.length ? cell.threads.map(id => "CPU " + id).join("  /  ")
                                          : qsTr("CPUs lógicas: —")
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: cell.byCore ? 1 : cell.threads.length
                ColumnLayout {
                    id: sample
                    required property int index
                    readonly property string prefix: cell.byCore && cell.core
                        ? "cpu.core." + cell.core.index + "."
                        : "cpu.logical." + cell.threads[index] + "."
                    readonly property var usage: cell.metrics[prefix + "utilization"]
                    readonly property var frequency: cell.metrics[prefix + "frequency"]
                    Layout.fillWidth: true
                    spacing: Theme.space4
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space8
                        Text {
                            text: !cell.physical && cell.core ? cell.core.label
                                  : cell.byCore ? I18n.utilization : "CPU " + cell.threads[sample.index]
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.meta
                            color: Theme.textSecondary
                        }
                        SampleValue { metric: sample.usage; label: I18n.utilization; Layout.preferredWidth: 64 }
                        SampleValue { metric: sample.frequency; label: I18n.frequency; Layout.preferredWidth: 74 }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 3
                        color: Format.metricAvailable(sample.usage) ? Theme.grid : "transparent"
                        Rectangle {
                            height: parent.height
                            width: Format.metricAvailable(sample.usage)
                                   ? parent.width * Math.min(1, Math.max(0, sample.usage.value / 100)) : 0
                            color: Theme.accent
                        }
                    }
                }
            }
        }
    }

    component SampleValue: Text {
        required property var metric
        required property string label
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignRight
        // display e unit já formam o par localizado; value conserva a escala bruta.
        text: Format.metricAvailable(metric) ? metric.display + (metric.unit ? " " + metric.unit : "") : "—"
        color: metric && metric.status === "permission-denied" ? Theme.warning
               : metric && metric.status === "error" ? Theme.error
               : Format.metricAvailable(metric) ? Theme.text : Theme.unavailable
        font.family: Theme.fontMono
        font.pixelSize: Theme.body
        Accessible.name: label + ": " + text
        HoverHandler { id: valueHover }
        ToolTip.visible: valueHover.hovered
        ToolTip.text: label + " · " + (Format.metricAvailable(metric) ? metric.source : (metric && metric.reason) || I18n.unavailable)
    }
}
