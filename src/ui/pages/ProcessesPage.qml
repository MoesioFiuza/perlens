import QtQuick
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
    readonly property bool sideInspect: width >= 980

    function applySelection(row) {
        const rec = processModel.recordAt(row)
        if (!rec || rec.pid === undefined) {
            selectedPid = -1
            selectedStart = 0
            selected = ({})
            return
        }
        selectedPid = rec.pid
        selectedStart = rec.starttime || 0
        selected = rec
    }

    function restoreSelection() {
        const row = processModel.findRow(selectedPid, selectedStart)
        table.selectedRow = row
        if (row >= 0)
            selected = processModel.recordAt(row)
        else if (selectedPid > 0)
            selected = selected
    }

    Connections {
        target: processModel
        function onCountChanged() { Qt.callLater(restoreSelection) }
    }

    RowLayout {
        anchors.fill: parent
        spacing: Theme.space12

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.space8

            RowLayout {
                Layout.fillWidth: true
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
                        onTextChanged: processModel.filter = text
                        Accessible.name: "Pesquisar processos"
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
                    text: processModel.count + " linhas"
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                }
            }

            TechnicalTable {
                id: table
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: processModel
                onHeaderActivated: function (column) { processModel.sortBy(column) }
                onRowActivated: function (row) { applySelection(row) }
            }

            Loader {
                visible: !page.sideInspect
                active: visible
                Layout.fillWidth: true
                Layout.preferredHeight: 168
                sourceComponent: inspectPane
            }

            DiagnosticNotes { categoryFilter: "processes" }
        }

        Loader {
            visible: page.sideInspect
            active: visible
            Layout.preferredWidth: 280
            Layout.maximumWidth: 320
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignTop
            sourceComponent: inspectPane
        }
    }

    Component {
        id: inspectPane
        GeometricFrame {
            ColumnLayout {
                width: parent.width
                spacing: 6
                Text {
                    text: I18n.inspect
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                    font.letterSpacing: 1.4
                }
                Text {
                    visible: !(page.selected && page.selected.pid)
                    text: I18n.selectProcess
                    color: Theme.textSecondary
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.meta
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                Repeater {
                    model: page.selected && page.selected.pid ? [
                        { k: "PID", v: String(page.selected.pid) },
                        { k: "Nome", v: page.selected.name || "—" },
                        { k: qsTr("Usuário"), v: page.selected.user || "—" },
                        { k: "UID", v: page.selected.uid >= 0 ? String(page.selected.uid) : "—" },
                        { k: "CPU", v: Number(page.selected.cpu).toFixed(1) + " %" },
                        { k: "Memória", v: Format.bytes(page.selected.memory) },
                        { k: "Estado", v: page.selected.state || "—" },
                        { k: "Threads", v: page.selected.threads > 0 ? String(page.selected.threads) : "—" },
                        { k: "Tempo", v: Format.duration(page.selected.elapsed) },
                        { k: "Starttime", v: page.selected.starttime ? String(page.selected.starttime) : "—" },
                        { k: "PPID", v: page.selected.ppid >= 0 ? String(page.selected.ppid) : "—" },
                        { k: "CPU time", v: Format.duration(page.selected.cpuTime) },
                        { k: "minflt", v: String(page.selected.minflt || 0) },
                        { k: "majflt", v: String(page.selected.majflt || 0) },
                        { k: "I/O leitura", v: page.selected.ioAvailable ? Format.bytes(page.selected.readBytes) : "—" },
                        { k: "I/O escrita", v: page.selected.ioAvailable ? Format.bytes(page.selected.writeBytes) : "—" },
                        { k: "Ctxt vol", v: page.selected.volCtx >= 0 ? String(page.selected.volCtx) : "—" },
                        { k: "Ctxt invol", v: page.selected.involCtx >= 0 ? String(page.selected.involCtx) : "—" },
                        { k: "cgroup", v: page.selected.cgroup || "—" },
                        { k: "Estado métrica", v: page.selected.status || "—" }
                    ] : []
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: modelData.k
                            color: Theme.textSecondary
                            font.family: Theme.fontUi
                            font.pixelSize: 12
                            Layout.preferredWidth: 92
                        }
                        Text {
                            text: modelData.v
                            color: Theme.text
                            font.family: Theme.fontMono
                            font.pixelSize: 12
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
    }
}
