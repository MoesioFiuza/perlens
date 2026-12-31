import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

Item {
    id: root
    anchors.fill: parent
    focus: true
    palette.button: Theme.surface
    palette.buttonText: Theme.text
    palette.base: Theme.surface
    palette.text: Theme.text
    palette.window: Theme.surface
    palette.windowText: Theme.text
    palette.highlight: Theme.hover
    palette.highlightedText: Theme.text

    property bool confirmDelete: false
    property string findText: ""
    property bool docsOpen: false
    property int bottomTab: 0
    property string libFilter: ""
    property bool consoleCollapsed: false
    property bool editorLocked: true
    readonly property bool windowed: luaStudio.dataSource === "window"
    readonly property bool historical: windowed || luaStudio.dataSource === "session"
    readonly property string activeSource: telemetry.demonstration ? "demo" : "live"
    readonly property var recordings: (session.library || []).slice()
        .filter(row => row.origin === root.activeSource)
        .map(row => ({ id: row.id, endNs: row.lastSampleNs,
                        label: row.name + " · " + new Date(row.startedUnix * 1000).toLocaleString(Qt.locale(), Locale.ShortFormat) }))
    readonly property bool hasScript: luaStudio.currentId.length > 0
    readonly property bool canRun: hasScript && !luaStudio.evalBusy
        && (!historical || (luaStudio.sessionId.length > 0 && recording.currentIndex >= 0
                            && recording.currentValue === luaStudio.sessionId && (!windowed || endMs.value > startMs.value)))

    function run() {
        if (root.windowed) root.forceActiveFocus()
        if (!canRun) return
        if (historical) luaStudio.runHistorical()
        else luaStudio.runManual()
    }

    function provenance(row) {
        const origin = row.origin === "demo" ? qsTr("Demo") : qsTr("Live")
        if (row.source === "window" || row.source === "session")
            return qsTr("Reprodução · %1 · %2").arg(origin).arg(Format.measure(row.at / 1e9, "s", 3))
        return origin + " · " + (row.sampledAtMs ? Qt.formatTime(new Date(row.sampledAtMs), "hh:mm:ss.zzz") : "—")
    }

    function scriptsOf(kind) {
        const all = luaStudio.library || []
        const out = []
        for (let i = 0; i < all.length; ++i)
            if (all[i].kind === kind)
                out.push(all[i])
        return out
    }

    function applyEditor() {
        const src = luaStudio.source || ""
        if (!editor)
            return
        root.editorLocked = false
        if (editor.text !== src)
            editor.text = src
        root.editorLocked = luaStudio.readOnly
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    FileDialog {
        id: importDlg
        title: I18n.importOn
        nameFilters: ["Lua (*.lua)"]
        fileMode: FileDialog.OpenFile
        onAccepted: luaStudio.importFromUrl(selectedFile)
    }
    FileDialog {
        id: exportDlg
        title: I18n.exportFile
        nameFilters: ["Lua (*.lua)"]
        fileMode: FileDialog.SaveFile
        onAccepted: luaStudio.exportToUrl(selectedFile)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space8

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8
            Text {
                text: I18n.luaStudio
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: Theme.subtitle
                font.capitalization: Font.AllUppercase
            }
            Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: luaStudio.evalBusy ? I18n.evalBusy : (luaStudio.isolationOk ? I18n.isolated : I18n.execBlocked)
                color: luaStudio.evalBusy ? Theme.textSecondary : (luaStudio.isolationOk ? Theme.contrast : Theme.warning)
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            GeometricButton { text: qsTr("Tentar novamente"); compact: true; visible: !luaStudio.evalBusy && !luaStudio.isolationOk; onActivated: luaStudio.probeWorker() }
            GeometricButton { text: I18n.validate; compact: true; enabled: root.hasScript && !luaStudio.evalBusy; onActivated: luaStudio.validate() }
            GeometricButton { text: I18n.run; compact: true; enabled: root.canRun; onActivated: root.run() }
            GeometricButton { text: I18n.cancel; compact: true; enabled: luaStudio.evalBusy; onActivated: luaStudio.cancel() }
            GeometricButton { text: I18n.close; compact: true; onActivated: luaStudio.open = false }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: luaStudio.dirty || luaStudio.pendingSelect.length > 0
            spacing: Theme.space8
            Text {
                text: I18n.dirtyNotice
                color: Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            GeometricButton { text: I18n.save; compact: true; enabled: !luaStudio.readOnly; onActivated: luaStudio.save() }
            GeometricButton {
                text: I18n.discard
                compact: true
                onActivated: {
                    const next = luaStudio.pendingSelect
                    luaStudio.select(next.length ? next : luaStudio.currentId, true)
                    root.applyEditor()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8
            Text {
                text: (luaStudio.dirty ? "● " : "") + (luaStudio.currentId || I18n.noScript)
                      + (luaStudio.readOnly ? "  ·  " + I18n.readOnly : "")
                      + (luaStudio.breakerTripped ? "  ·  " + I18n.breaker : "")

                color: luaStudio.dirty || luaStudio.breakerTripped ? Theme.accent : Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }

        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal

            ShapeFrame {
                SplitView.preferredWidth: 260
                SplitView.minimumWidth: 200
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 4
                    TextField {
                        Layout.fillWidth: true
                        placeholderText: I18n.search
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        background: Rectangle { color: Theme.surface; border.color: Theme.structure }
                        onTextChanged: root.libFilter = text
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: {
                            const groups = [
                                { title: I18n.internals, kind: "internal" },
                                { title: I18n.templates, kind: "template" },
                                { title: I18n.customScripts, kind: "custom" }
                            ]
                            const rows = []
                            const q = (root.libFilter || "").toLowerCase()
                            for (let g = 0; g < groups.length; ++g) {
                                const items = root.scriptsOf(groups[g].kind)
                                const vis = []
                                for (let i = 0; i < items.length; ++i) {
                                    const id = String(items[i].id)
                                    if (!q || id.toLowerCase().indexOf(q) >= 0)
                                        vis.push(items[i])
                                }
                                if (vis.length) {
                                    rows.push({ section: true, title: groups[g].title })
                                    for (let i = 0; i < vis.length; ++i)
                                        rows.push(vis[i])
                                }
                            }
                            return rows
                        }
                        delegate: Rectangle {
                            width: ListView.view.width
                            height: modelData.section ? 22 : 26
                            color: (!modelData.section && modelData.id === luaStudio.currentId) ? Theme.surface : "transparent"
                            Text {
                                anchors.fill: parent
                                anchors.margins: 4
                                text: modelData.section ? modelData.title
                                      : (modelData.id
                                         + (modelData.enabled ? " ●" : "")
                                         + (modelData.breaker ? " ▣" : ""))
                                color: modelData.section ? Theme.accent
                                       : (modelData.breaker ? Theme.accent
                                          : (modelData.enabled ? Theme.text : Theme.textSecondary))
                                font.family: Theme.fontMono
                                font.pixelSize: modelData.section ? 10 : 11
                                font.letterSpacing: modelData.section ? 1.2 : 0
                                elide: Text.ElideRight
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: !modelData.section
                                onClicked: {
                                    luaStudio.select(modelData.id)
                                    root.applyEditor()
                                }
                            }
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 4
                        GeometricButton { text: I18n.create; compact: true; onActivated: luaStudio.createScript("custom.novo") }
                        GeometricButton { text: I18n.duplicate; compact: true; onActivated: luaStudio.duplicateScript(luaStudio.currentId + ".copy") }
                        GeometricButton { text: I18n.save; compact: true; onActivated: luaStudio.save(); enabled: !luaStudio.readOnly }
                        GeometricButton {
                            text: I18n.moreActions
                            compact: true
                            onActivated: moreMenu.popup()
                        }
                    }
                    Menu {
                        id: moreMenu
                        MenuItem { text: I18n.importOn; onTriggered: luaStudio.importAuthorized ? importDlg.open() : luaStudio.authorizeImport(true) }
                        MenuItem { text: I18n.exportFile; onTriggered: exportDlg.open() }
                        MenuItem { text: I18n.enable; onTriggered: luaStudio.setEnabled(true) }
                        MenuItem { text: I18n.disable; onTriggered: luaStudio.setEnabled(false) }
                        MenuItem {
                            text: root.confirmDelete ? I18n.confirmDelete : I18n.remove
                            onTriggered: {
                                if (!root.confirmDelete) { root.confirmDelete = true; return }
                                luaStudio.deleteScript(true)
                                root.confirmDelete = false
                            }
                        }
                    }
                }
            }

            SplitView {
                SplitView.fillWidth: true
                orientation: Qt.Vertical

                SplitView {
                    SplitView.fillHeight: true
                    orientation: Qt.Horizontal

                    ShapeFrame {
                        SplitView.fillWidth: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 4
                            RowLayout {
                                TextField {
                                    id: findField
                                    Layout.preferredWidth: 180
                                    placeholderText: qsTr("Buscar no script")
                                    color: Theme.text
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    placeholderTextColor: Theme.textSecondary
                                    background: Rectangle { color: Theme.surface; border.color: Theme.structure }
                                    onAccepted: {
                                        const i = editor.text.indexOf(text, editor.cursorPosition)
                                        if (i >= 0) editor.cursorPosition = i + text.length
                                    }
                                }
                                GeometricButton {
                                    text: luaStudio.editorFollowTheme ? I18n.editorTheme : I18n.editorDark
                                    compact: true
                                    onActivated: luaStudio.editorFollowTheme = !luaStudio.editorFollowTheme
                                }
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                color: luaStudio.editorFollowTheme ? Theme.surface : "#141414"
                                Flickable {
                                    id: codeView
                                    anchors.fill: parent
                                    clip: true
                                    contentWidth: Math.max(width, gutter.width + editor.contentWidth + editor.leftPadding + editor.rightPadding)
                                    contentHeight: Math.max(height, editor.contentHeight + editor.topPadding + editor.bottomPadding)
                                    boundsBehavior: Flickable.StopAtBounds
                                    ScrollBar.vertical: ScrollBar {}
                                    ScrollBar.horizontal: ScrollBar {}
                                    Text {
                                        id: gutter
                                        width: 40
                                        y: editor.topPadding
                                        rightPadding: 8
                                        horizontalAlignment: Text.AlignRight
                                        color: luaStudio.editorFollowTheme ? Theme.textSecondary : "#A39E96"
                                        font: editor.font
                                        text: Array.from({length: editor.text.split("\n").length}, (_, i) => i + 1).join("\n")
                                    }
                                    TextArea {
                                        id: editor
                                        x: gutter.width
                                        width: codeView.contentWidth - gutter.width
                                        height: codeView.contentHeight
                                        readOnly: root.editorLocked
                                        wrapMode: TextEdit.NoWrap
                                        selectByMouse: true
                                        persistentSelection: true
                                        color: luaStudio.editorFollowTheme ? Theme.text : "#E8E4DC"
                                        font.family: Theme.fontMono
                                        font.pixelSize: 13
                                        background: null
                                        onTextChanged: if (!luaStudio.readOnly && text !== luaStudio.source) luaStudio.source = text
                                        onCursorRectangleChanged: {
                                            if (!activeFocus) return
                                            const rect = cursorRectangle
                                            codeView.contentY = Math.max(0, Math.min(rect.y,
                                                Math.max(codeView.contentY, rect.y + rect.height - codeView.height)))
                                            codeView.contentX = Math.max(0, Math.min(x + rect.x,
                                                Math.max(codeView.contentX, x + rect.x + rect.width - codeView.width)))
                                        }
                                        Keys.onPressed: (e) => {
                                            if (e.key === Qt.Key_Tab && !readOnly) {
                                                insert(cursorPosition, "  ")
                                                e.accepted = true
                                            }
                                        }
                                        LuaHighlighter {
                                            document: editor.textDocument
                                            followTheme: luaStudio.editorFollowTheme
                                            textColor: editor.color
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SplitView {
                        visible: root.docsOpen
                        SplitView.preferredWidth: 280
                        SplitView.minimumWidth: 180
                        orientation: Qt.Vertical
                        ShapeFrame {
                            SplitView.preferredHeight: 160
                            SplitView.minimumHeight: 96
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 8
                                Text { text: I18n.metricCatalog; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; font.letterSpacing: 1.2 }
                                ListView {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    clip: true
                                    model: {
                                        const all = luaStudio.completions || []
                                        const q = findField.text
                                        const out = []
                                        for (let i = 0; i < all.length && out.length < 40; ++i) {
                                            if (!q || String(all[i].label).indexOf(q) >= 0)
                                                out.push(all[i])
                                        }
                                        return out
                                    }
                                    delegate: Text {
                                        width: ListView.view.width
                                        text: modelData.label
                                        color: Theme.textSecondary
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: editor.insert(editor.cursorPosition, modelData.insert || modelData.label)
                                        }
                                    }
                                }
                            }
                        }
                        ShapeFrame {
                            SplitView.fillHeight: true
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 8
                                Text { text: I18n.apiPublic; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; font.letterSpacing: 1.2 }
                                Flickable {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    contentHeight: docsCol.implicitHeight
                                    clip: true
                                    Column {
                                        id: docsCol
                                        width: parent.width
                                        spacing: 8
                                        Repeater {
                                            model: luaStudio.apiDocs
                                            Column {
                                                width: docsCol.width
                                                spacing: 2
                                                Text { text: modelData.signature; color: Theme.text; font.family: Theme.fontMono; font.pixelSize: 12; wrapMode: Text.WordWrap; width: parent.width }
                                                Text { text: modelData.returns; color: Theme.contrast; font.family: Theme.fontMono; font.pixelSize: 11 }
                                                Text { text: modelData.notes; color: Theme.textSecondary; font.family: Theme.fontUi; font.pixelSize: 12; wrapMode: Text.WordWrap; width: parent.width }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                ShapeFrame {
                    SplitView.preferredHeight: root.consoleCollapsed ? consoleHeader.implicitHeight + 16 : 180
                    SplitView.minimumHeight: consoleHeader.implicitHeight + 16
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: Theme.space8
                        spacing: Theme.space8
                        Flow {
                            id: consoleHeader
                            Layout.fillWidth: true
                            spacing: Theme.space8
                            Row {
                                height: 32
                                spacing: Theme.space12
                                Repeater {
                                    model: [I18n.consoleLabel, I18n.results, I18n.evidence, I18n.history]
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData
                                        color: root.bottomTab === index ? Theme.accent : Theme.textSecondary
                                        font.family: Theme.fontMono
                                        font.pixelSize: Theme.meta
                                        Accessible.role: Accessible.PageTab
                                        Accessible.name: text
                                        Accessible.onPressAction: root.bottomTab = index
                                        activeFocusOnTab: true
                                        Keys.onReturnPressed: root.bottomTab = index
                                        Keys.onSpacePressed: root.bottomTab = index
                                        MouseArea { anchors.fill: parent; onClicked: root.bottomTab = index }
                                    }
                                }
                            }
                            GeometricButton { text: I18n.copy; compact: true; onActivated: luaStudio.copyConsole() }
                            GeometricButton { text: I18n.clear; compact: true; onActivated: luaStudio.clearConsole() }
                            GeometricButton { text: I18n.docs; compact: true; onActivated: root.docsOpen = !root.docsOpen }
                            GeometricButton {
                                text: root.consoleCollapsed ? qsTr("Expandir") : qsTr("Recolher")
                                compact: true
                                onActivated: root.consoleCollapsed = !root.consoleCollapsed
                            }
                        }
                        ListView {
                            visible: !root.consoleCollapsed && root.bottomTab === 0
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: luaStudio.console
                            onCountChanged: positionViewAtEnd()
                            delegate: Text {
                                width: ListView.view.width
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: modelData.kind + "  " + modelData.text
                                color: modelData.kind === "warn" ? Theme.warning
                                     : (modelData.kind === "error" || modelData.kind === "timeout" || modelData.kind === "breaker" ? Theme.error : Theme.text)
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                        }
                        ListView {
                            id: resultsView
                            visible: !root.consoleCollapsed && root.bottomTab === 1
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: luaStudio.derivedMetrics
                            Text {
                                visible: resultsView.count === 0
                                text: luaStudio.evalBusy ? I18n.evalBusy : qsTr("Sem métricas derivadas")
                                color: Theme.textSecondary
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.meta
                            }
                            delegate: Text {
                                width: ListView.view.width
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: Format.metricName(modelData.id, modelData.name || qsTr("Métrica do script"))
                                      + "  " + Format.measure(modelData.value, modelData.unit, 3)
                                      + "  ·  " + root.provenance(modelData)
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                        }
                        ListView {
                            id: diagnosticsView
                            visible: !root.consoleCollapsed && root.bottomTab === 2
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: luaStudio.customDiagnostics
                            Text {
                                visible: diagnosticsView.count === 0
                                text: luaStudio.evalBusy ? I18n.evalBusy : qsTr("Sem diagnósticos do script")
                                color: Theme.textSecondary
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.meta
                            }
                            delegate: Column {
                                width: ListView.view.width
                                Text { text: modelData.title + " · " + root.provenance(modelData); textFormat: Text.PlainText; color: Theme.text; font.family: Theme.fontUi; font.pixelSize: 12; wrapMode: Text.Wrap; width: parent.width }
                                Text {
                                    width: parent.width
                                    textFormat: Text.PlainText
                                    text: [modelData.observation, modelData.hypothesis, modelData.limitations].filter(Boolean).join("\n")
                                    color: Theme.textSecondary
                                    font.family: Theme.fontUi
                                    font.pixelSize: Theme.meta
                                    wrapMode: Text.Wrap
                                }
                                Text {
                                    text: (modelData.evidence || []).join(" · ")
                                    textFormat: Text.PlainText
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                    width: parent.width
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: modelData.source === root.activeSource
                                        onClicked: telemetry.inspectEvidence(modelData.evidence || [], modelData.at, 60)
                                    }
                                }
                            }
                        }
                        ListView {
                            visible: !root.consoleCollapsed && root.bottomTab === 3
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: luaStudio.console.slice().filter(row => row.kind === "ok")
                            delegate: Text {
                                width: ListView.view.width
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: modelData.text
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }

        CollapsibleSection {
            title: qsTr("Execução")
            Layout.fillWidth: true
            expanded: false
            Text {
                Layout.fillWidth: true
                visible: !luaStudio.isolationOk && !luaStudio.evalBusy
                text: luaStudio.isolationDetail || I18n.workerWaiting
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.warning
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("CPU %1 · Memória %2 · Processo isolado %3 · IPC %4 · Execução %5")
                      .arg(Format.measure(luaStudio.runtime.mainCpu, "%"))
                      .arg(Format.bytes(luaStudio.runtime.mainRss))
                      .arg(Format.bytes(luaStudio.runtime.workerRss))
                      .arg(Format.measure(luaStudio.runtime.ipcMs, "ms", 2))
                      .arg(Format.measure(luaStudio.runtime.evalMs, "ms", 2))
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8
            ComboBox {
                Accessible.name: qsTr("Fonte do script")
                Layout.preferredWidth: 190
                model: [{id: root.activeSource, label: telemetry.demonstration ? qsTr("Demo · 60 s") : qsTr("Live · 60 s")},
                        {id: "session", label: qsTr("Sessão completa")}, {id: "window", label: qsTr("Intervalo da sessão")}]
                textRole: "label"
                valueRole: "id"
                currentIndex: root.windowed ? 2 : (root.historical ? 1 : 0)
                onActivated: luaStudio.dataSource = currentValue
                font.family: Theme.fontMono
                font.pixelSize: 11
            }
            ComboBox {
                id: recording
                visible: root.historical
                Layout.fillWidth: true
                Layout.minimumWidth: 160
                Accessible.name: qsTr("Sessão gravada")
                model: root.recordings
                textRole: "label"
                valueRole: "id"
                enabled: count > 0
                currentIndex: root.recordings.findIndex(row => row.id === luaStudio.sessionId)
                displayText: count === 0 ? qsTr("Sem sessões") : (currentIndex < 0 ? qsTr("Selecione uma sessão") : currentText)
                onActivated: index => {
                    luaStudio.sessionId = root.recordings[index].id
                    luaStudio.windowStartNs = 0
                    luaStudio.windowEndNs = Math.ceil(root.recordings[index].endNs / 1e6) * 1e6
                }
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            RowLayout {
                visible: root.windowed && recording.currentIndex >= 0
                Text {
                    text: qsTr("Início (ms)")
                    color: Theme.text
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.meta
                }
                SpinBox {
                    id: startMs
                    Layout.preferredWidth: 154
                    Accessible.name: qsTr("Início em milissegundos")
                    editable: true
                    from: 0
                    to: 2147483647
                    value: Math.floor(luaStudio.windowStartNs / 1e6)
                    onValueModified: luaStudio.windowStartNs = value * 1e6
                }
                Text {
                    text: qsTr("Fim (ms)")
                    color: endMs.value > startMs.value ? Theme.text : Theme.warning
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.meta
                }
                SpinBox {
                    id: endMs
                    Layout.preferredWidth: 154
                    Accessible.name: qsTr("Fim em milissegundos")
                    editable: true
                    from: 0
                    to: 2147483647
                    value: Math.ceil(luaStudio.windowEndNs / 1e6)
                    onValueModified: luaStudio.windowEndNs = value * 1e6
                }
            }
            Text {
                visible: root.historical && (!root.windowed || recording.currentIndex < 0)
                text: telemetry.demonstration ? qsTr("Demo · Somente leitura") : qsTr("Live · Somente leitura")
                color: Theme.textSecondary
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
            }
            GeometricButton {
                visible: !root.historical
                text: luaStudio.integrateDiagnostics ? I18n.integrateDiag : I18n.isolateDiag
                compact: true
                onActivated: luaStudio.integrateDiagnostics = !luaStudio.integrateDiagnostics
            }
            GeometricButton {
                visible: !root.historical
                text: luaStudio.persistDerived ? I18n.persistOn : I18n.persistOff
                compact: true
                checked: luaStudio.persistDerived
                onActivated: luaStudio.persistDerived = !luaStudio.persistDerived
            }
        }
        Text {
            visible: root.windowed && recording.currentIndex >= 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: endMs.value <= startMs.value ? qsTr("Escolha um fim posterior ao início.")
                : (telemetry.demonstration ? qsTr("Demo · Somente leitura") : qsTr("Live · Somente leitura"))
            color: endMs.value <= startMs.value ? Theme.warning : Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
        }
    }

    Connections {
        target: luaStudio
        function onCurrentChanged() { root.applyEditor() }
        function onOpenChanged() { if (luaStudio.open) root.applyEditor() }
        function onConsoleChanged() {
            const rows = luaStudio.console
            if (!rows.length) return
            const kind = rows[rows.length - 1].kind
            if (kind === "error" || kind === "timeout" || kind === "breaker" || kind === "warn") {
                root.consoleCollapsed = false
                root.bottomTab = 0
            }
        }
    }

    Component.onCompleted: Qt.callLater(applyEditor)

    Shortcut { sequences: ["Ctrl+S"]; onActivated: luaStudio.save() }
    Shortcut { sequences: ["Ctrl+Return"]; enabled: root.canRun; onActivated: root.run() }
    Shortcut { sequences: ["Ctrl+F"]; onActivated: findField.forceActiveFocus() }
    Shortcut { sequences: ["Ctrl+Z"]; onActivated: editor.undo() }
    Shortcut { sequences: ["Ctrl+Shift+Z"]; onActivated: editor.redo() }
    Shortcut { sequences: ["Ctrl+Y"]; onActivated: editor.redo() }
}
