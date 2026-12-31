import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    id: page
    indexLabel: "07"
    title: I18n.processes

    property int selectedPid: -1
    property var selectedStart: 0
    property var selected: ({})
    readonly property bool inspecting: selected.pid !== undefined
    readonly property bool sideInspect: workspace.width >= 980
    readonly property bool waiting: !telemetry.demonstration && telemetry.collectionState !== "live"
                                    && telemetry.collectionState !== "not-implemented"

    function applySelection(row) {
        const rec = processModel.recordAt(row)
        if (!rec || !(rec.pid > 0) || rec.starttime === undefined || rec.starttime === null) {
            table.selectedRow = -1
            selectedPid = -1
            selectedStart = 0
            selected = ({})
            return
        }
        table.selectedRow = row
        selectedPid = rec.pid
        selectedStart = rec.starttime
        selected = rec
    }

    function restoreSelection() {
        if (selectedPid <= 0)
            return
        // O filtro e a rotação da amostra podem ocultar a mesma identidade.
        const row = processModel.findRow(selectedPid, selectedStart)
        table.selectedRow = row
        selected = row >= 0 ? processModel.recordAt(row) : ({})
    }

    Connections {
        target: processModel
        function onCountChanged() { Qt.callLater(restoreSelection) }
        function onDataChanged() { Qt.callLater(restoreSelection) }
        function onLayoutChanged() { Qt.callLater(restoreSelection) }
    }

    GridLayout {
        id: workspace
        anchors.fill: parent
        columns: page.sideInspect && page.inspecting ? 2 : 1
        columnSpacing: Theme.space12
        rowSpacing: Theme.space12

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.space8

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: false
                spacing: Theme.space12
                ShapeFrame {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    cut: 6
                    fill: Theme.surface
                    stroke: search.activeFocus ? Theme.focus : Theme.structure
                    TextInput {
                        id: search
                        anchors.fill: parent
                        anchors.margins: 8
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: 13
                        clip: true
                        text: processModel.filter
                        onTextEdited: processModel.filter = text
                        Accessible.name: qsTr("Pesquisar processos")
                    }
                    Text {
                        visible: search.text.length === 0 && !search.activeFocus
                        anchors.verticalCenter: parent.verticalCenter
                        x: 8
                        text: qsTr("Nome, PID ou usuário")
                        color: Theme.textSecondary
                        font.family: Theme.fontUi
                        font.pixelSize: 12
                    }
                }
                Text {
                    visible: processModel.count > 0 || !!processModel.filter
                    text: {
                        const count = Format.number(processModel.count, 0)
                        if (telemetry.demonstration)
                            return processModel.filter ? qsTr("Demo · %1 no filtro").arg(count)
                                                       : qsTr("Amostra Demo: %1").arg(count)
                        return processModel.filter ? qsTr("%1 no filtro · Amostra monitorada de até 400").arg(count)
                                                   : qsTr("Amostra monitorada: %1 · Limite: 400").arg(count)
                    }
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                }
            }

            TechnicalTable {
                id: table
                visible: processModel.count > 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 1
                model: processModel
                columnWeights: [0.11, 0.30, 0.16, 0.13, 0.18, 0.12]
                onHeaderActivated: function (column) { processModel.sortBy(column) }
                onRowActivated: function (row) { page.applySelection(row) }
            }

            GeometricEmptyState {
                visible: processModel.count === 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                title: telemetry.collectionState === "not-implemented" ? qsTr("Processos indisponíveis")
                       : telemetry.collectionPaused && page.waiting ? I18n.collectionPaused
                       : page.waiting ? I18n.waitingSample
                       : processModel.filter ? qsTr("Nenhum processo corresponde ao filtro")
                       : qsTr("Nenhum processo na amostra")
            }

            DiagnosticNotes { categoryFilter: "processes"; Layout.fillHeight: false }
        }

        Loader {
            visible: page.inspecting
            active: page.inspecting
            Layout.fillWidth: !page.sideInspect
            Layout.fillHeight: page.sideInspect
            Layout.preferredWidth: page.sideInspect ? Math.min(376, workspace.width * 0.32) : 0
            Layout.preferredHeight: page.sideInspect ? 0 : Math.min(288, workspace.height * 0.42)
            sourceComponent: inspectPane
        }
    }

    Component {
        id: inspectPane
        GeometricFrame {
            id: frame
            readonly property var record: page.selected
            implicitHeight: 184
            ColumnLayout {
                width: parent.width
                height: Math.max(0, frame.height - 2 * Theme.space12)
                spacing: Theme.space8
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    spacing: Theme.space8
                    Rectangle {
                        implicitWidth: Theme.space8
                        implicitHeight: Theme.space8
                        rotation: 45
                        color: Theme.accent
                    }
                    Text {
                        text: I18n.inspect
                        color: Theme.text
                        font.family: Theme.fontDisplay
                        font.capitalization: Font.AllUppercase
                        font.pixelSize: Theme.subtitle
                    }
                    Text {
                        text: "PID " + page.selectedPid
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.meta
                        Layout.fillWidth: true
                    }
                    GeometricButton {
                        compact: true
                        text: I18n.close
                        onActivated: page.applySelection(-1)
                    }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
                Flickable {
                    id: scroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 1
                    contentWidth: width
                    contentHeight: details.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    ScrollBar.vertical: ScrollBar {}
                    Connections {
                        target: page
                        function onSelectedPidChanged() { scroll.contentY = 0 }
                        function onSelectedStartChanged() { scroll.contentY = 0 }
                    }
                    GridLayout {
                        id: details
                        width: Math.max(0, scroll.width - Theme.space12)
                        columns: page.sideInspect ? 1 : 2
                        columnSpacing: Theme.space24
                        rowSpacing: Theme.space8
                        Detail { label: I18n.name; value: frame.record.name || "—" }
                        Detail { label: I18n.state; value: frame.record.state || "—" }
                        Detail { label: "CPU"; value: frame.record.cpuAvailable ? Format.measure(frame.record.cpu, "%", 1) : "—" }
                        Detail { label: I18n.memory; value: Format.bytes(frame.record.memory) }
                        Detail { label: qsTr("Amostra"); value: frame.record.reused ? qsTr("Reutilizada") : qsTr("Atual") }
                        Detail { label: qsTr("Metadados"); value: frame.record.metadataReused ? qsTr("Reutilizados") : qsTr("Atuais") }
                        Detail { label: qsTr("Tempo decorrido"); value: Format.duration(frame.record.elapsed) }
                        Detail { label: qsTr("Tempo de CPU"); value: Format.duration(frame.record.cpuTime) }
                        Detail { label: qsTr("Início (ticks)"); value: String(page.selectedStart) }
                        Detail { label: "PPID"; value: frame.record.ppid >= 0 ? String(frame.record.ppid) : "—" }
                        Detail { label: qsTr("Falhas menores"); value: Format.number(frame.record.minflt, 0) }
                        Detail { label: qsTr("Falhas maiores"); value: Format.number(frame.record.majflt, 0) }
                        Detail { label: qsTr("Usuário"); value: frame.record.user || "—" }
                        Detail { label: "UID"; value: frame.record.uid >= 0 ? String(frame.record.uid) : "—" }
                        Detail { label: I18n.read; value: Format.bytes(frame.record.readBytes) }
                        Detail { label: I18n.write; value: Format.bytes(frame.record.writeBytes) }
                        Detail { label: qsTr("Trocas voluntárias"); value: frame.record.volCtx >= 0 ? Format.number(frame.record.volCtx, 0) : "—" }
                        Detail { label: qsTr("Trocas involuntárias"); value: frame.record.involCtx >= 0 ? Format.number(frame.record.involCtx, 0) : "—" }
                        Detail { label: "Threads"; value: frame.record.threads >= 0 ? Format.number(frame.record.threads, 0) : "—" }
                        Detail { label: "cgroup"; value: frame.record.cgroup || "—" }
                    }
                }
            }
        }
    }

    component Detail: RowLayout {
        id: detail
        required property string label
        required property string value
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        spacing: Theme.space8
        Text {
            text: detail.label
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            Layout.preferredWidth: 116
            wrapMode: Text.WordWrap
        }
        Text {
            text: detail.value
            textFormat: Text.PlainText
            color: text === "—" ? Theme.unavailable : Theme.text
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignRight
            wrapMode: Text.Wrap
        }
    }
}
