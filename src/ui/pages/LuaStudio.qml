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

    property bool confirmDelete: false
    property string findText: ""
    property bool docsOpen: false
    property int bottomTab: 0
    property string libFilter: ""
    property bool consoleCollapsed: false
    property bool editorLocked: true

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
                text: luaStudio.isolationOk ? I18n.isolated
                      : (I18n.execBlocked + " · " + (luaStudio.isolationDetail || I18n.workerWaiting))
                color: luaStudio.isolationOk ? Theme.contrast : Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            Text {
                visible: luaStudio.evalBusy
                text: I18n.evalBusy
                color: Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            Item { Layout.fillWidth: true }
            GeometricButton { text: I18n.validate; compact: true; enabled: !luaStudio.evalBusy; onActivated: luaStudio.validate() }
            GeometricButton { text: I18n.run; compact: true; enabled: !luaStudio.evalBusy; onActivated: luaStudio.runManual() }
            GeometricButton { text: I18n.historical; compact: true; enabled: !luaStudio.evalBusy; onActivated: luaStudio.runHistorical() }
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
                            delegate: Text {
                                width: ListView.view.width
                                wrapMode: Text.WordWrap
                                text: modelData.kind + "  " + modelData.text
                                color: modelData.kind === "error" || modelData.kind === "timeout" || modelData.kind === "breaker" ? Theme.accent : Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                        }
                        ListView {
                            visible: !root.consoleCollapsed && root.bottomTab === 1
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: luaStudio.derivedMetrics
                            delegate: Text {
                                width: ListView.view.width
                                text: Format.metricName(modelData.id, modelData.name || qsTr("Métrica do script"))
                                      + "  " + Format.measure(modelData.value, modelData.unit, 3)
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                        }
                        ListView {
                            visible: !root.consoleCollapsed && root.bottomTab === 2
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: luaStudio.customDiagnostics
                            delegate: Column {
                                width: ListView.view.width
                                Text { text: modelData.title; color: Theme.text; font.family: Theme.fontUi; font.pixelSize: 12; wrapMode: Text.WordWrap; width: parent.width }
                                Text {
                                    text: (modelData.evidence || []).join(" · ")
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                    width: parent.width
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: telemetry.inspectEvidence(modelData.evidence || [], 0, 60)
                                    }
                                }
                            }
                        }
                        ListView {
                            visible: !root.consoleCollapsed && root.bottomTab === 3
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: luaStudio.console
                            delegate: Text {
                                width: ListView.view.width
                                visible: modelData.kind === "ok"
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
                width: parent.width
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
                model: [{id: "live", label: I18n.live}, {id: "demo", label: I18n.demonstration},
                        {id: "session", label: qsTr("Sessão")}, {id: "window", label: qsTr("Janela atual")}]
                textRole: "label"
                valueRole: "id"
                currentIndex: Math.max(0, indexOfValue(luaStudio.dataSource))
                onActivated: luaStudio.dataSource = currentValue
                font.family: Theme.fontMono
                font.pixelSize: 11
            }
            TextField {
                visible: luaStudio.dataSource === "session"
                placeholderText: qsTr("ID da sessão")
                text: luaStudio.sessionId
                onEditingFinished: luaStudio.sessionId = text
                font.family: Theme.fontMono
                color: Theme.text
                Layout.preferredWidth: 160
                background: Rectangle { color: Theme.surface; border.color: Theme.structure }
            }
            GeometricButton {
                text: luaStudio.integrateDiagnostics ? I18n.integrateDiag : I18n.isolateDiag
                compact: true
                onActivated: luaStudio.integrateDiagnostics = !luaStudio.integrateDiagnostics
            }
            GeometricButton {
                text: luaStudio.persistDerived ? I18n.persistOn : I18n.persistOff
                compact: true
                checked: luaStudio.persistDerived
                onActivated: luaStudio.persistDerived = !luaStudio.persistDerived
            }
        }
    }

    Connections {
        target: luaStudio
        function onCurrentChanged() { root.applyEditor() }
        function onOpenChanged() { if (luaStudio.open) { luaStudio.probeWorker(); root.applyEditor() } }
    }

    Component.onCompleted: Qt.callLater(applyEditor)

    Shortcut { sequences: ["Ctrl+S"]; onActivated: luaStudio.save() }
    Shortcut { sequences: ["Ctrl+Return"]; onActivated: luaStudio.runManual() }
    Shortcut { sequences: ["Ctrl+F"]; onActivated: findField.forceActiveFocus() }
    Shortcut { sequences: ["Ctrl+Z"]; onActivated: editor.undo() }
    Shortcut { sequences: ["Ctrl+Shift+Z"]; onActivated: editor.redo() }
    Shortcut { sequences: ["Ctrl+Y"]; onActivated: editor.redo() }
}
