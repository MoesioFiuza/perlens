import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import PerfLens

// Session Library: cabeçalho, biblioteca agrupada por aplicação e painel
// contextual. Os painéis são GeometricPanel (dimensionados pelo layout).
Item {
    id: root
    objectName: "sessionLibraryPage"
    anchors.fill: parent

    readonly property var detail: sessionLibrary.detail
    readonly property bool hasDetail: !!detail.id
    // detail | edit | associate | delete
    property string mode: "detail"
    // Sessões alvo da associação: a seleção múltipla ou a sessão aberta.
    property var targets: []
    property bool asSecondary: false
    property var declaredKeys: []
    readonly property bool compact: width < 1180
    readonly property int panelWidth: Math.max(360, Math.min(560, Math.round(width * 0.36)))

    function close() {
        sessionLibrary.cancelSummaries()
        session.setOverlay("")
    }
    function openAssociate(ids) {
        targets = ids
        asSecondary = false
        choiceFilter.text = ""
        mode = "associate"
    }
    function localPath(url) { return decodeURIComponent(url.toString().replace(/^file:\/\//, "")) }

    Connections {
        target: sessionLibrary
        function onCurrentIdChanged() { root.mode = "detail" }
    }
    onModeChanged: {
        if (mode !== "edit") return
        declaredKeys = (detail.declared || []).map(d => ({ key: d.key, label: d.label }))
        editor.load()
    }
    Component.onCompleted: list.forceActiveFocus()
    Component.onDestruction: sessionLibrary.cancelSummaries()

    component Field: Item {
        id: field
        property alias text: input.text
        property string placeholder: ""
        property bool mono: false
        property int limit: 120
        signal edited()
        implicitHeight: 36
        implicitWidth: 200
        ShapeFrame {
            anchors.fill: parent
            cut: 6
            fill: Theme.surface
            stroke: input.activeFocus ? Theme.focus : Theme.structure
        }
        TextInput {
            id: input
            anchors.fill: parent
            anchors.leftMargin: Theme.space12
            anchors.rightMargin: Theme.space12
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.text
            selectionColor: Theme.accent
            selectedTextColor: Theme.surface
            selectByMouse: true
            maximumLength: field.limit
            font.family: field.mono ? Theme.fontMono : Theme.fontUi
            font.pixelSize: field.mono ? 13 : Theme.body
            Accessible.name: field.placeholder
            onTextEdited: field.edited()
        }
        Text {
            anchors.fill: input
            verticalAlignment: Text.AlignVCenter
            visible: input.text.length === 0 && !input.activeFocus
            text: field.placeholder
            color: Theme.textSecondary
            font: input.font
            elide: Text.ElideRight
        }
    }

    component Caption: Text {
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
        elide: Text.ElideRight
    }

    component SectionTitle: ColumnLayout {
        property alias text: heading.text
        property string note: ""
        Layout.fillWidth: true
        Layout.topMargin: Theme.space12
        spacing: Theme.space4
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8
            Rectangle { implicitWidth: 8; implicitHeight: 8; rotation: 45; color: Theme.accent }
            Text {
                id: heading
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: Theme.subtitle
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 1
            }
            Caption { text: parent.parent.note; Layout.fillWidth: true; horizontalAlignment: Text.AlignRight }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
    }

    component InfoRow: RowLayout {
        property string label: ""
        property string value: ""
        property bool known: true
        Layout.fillWidth: true
        spacing: Theme.space12
        Caption {
            text: parent.label
            Layout.preferredWidth: 148
            Layout.alignment: Qt.AlignTop
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
        Text {
            text: parent.value
            color: parent.known ? Theme.text : Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: 13
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    // Botão com lista de opções; a lista é opaca e fecha ao escolher.
    component Choice: GeometricButton {
        id: choice
        property string label: ""
        property string value: ""
        property var options: []
        signal picked(string id)
        readonly property string current: {
            for (let i = 0; i < options.length; ++i)
                if (options[i].id === value) return options[i].name
            return ""
        }
        compact: true
        text: label + ": " + current
        checked: menu.opened
        onActivated: menu.opened ? menu.close() : menu.open()
        Popup {
            id: menu
            y: choice.height + 4
            width: Math.max(choice.width, 240)
            padding: 4
            height: Math.min(optionList.contentHeight + 8, 320)
            background: ShapeFrame { cut: 6; fill: Theme.surface; stroke: Theme.contrast }
            contentItem: ListView {
                id: optionList
                clip: true
                model: choice.options
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Item {
                    id: option
                    required property var modelData
                    width: ListView.view.width
                    height: 34
                    activeFocusOnTab: true
                    function choose() { menu.close(); choice.picked(modelData.id) }
                    Keys.onReturnPressed: choose()
                    Rectangle {
                        anchors.fill: parent
                        color: pick.containsMouse || option.activeFocus ? Theme.hover : Theme.surface
                    }
                    Rectangle {
                        visible: option.modelData.id === choice.value
                        width: 3; height: parent.height; color: Theme.accent
                    }
                    Text {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.space12
                        anchors.rightMargin: Theme.space8
                        verticalAlignment: Text.AlignVCenter
                        text: option.modelData.name
                        color: Theme.text
                        font.family: Theme.fontUi
                        font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        id: pick
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: option.choose()
                    }
                }
            }
        }
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space12

        // --- cabeçalho ------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space12
            Text {
                text: qsTr("Session Library")
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: 28
                font.capitalization: Font.AllUppercase
            }
            Text {
                text: {
                    const n = sessionLibrary.sessionCount
                    const a = sessionLibrary.applicationCount
                    let t = n === 1 ? qsTr("1 sessão") : qsTr("%1 sessões").arg(n)
                    t += "  ·  " + (a === 1 ? qsTr("1 aplicação") : qsTr("%1 aplicações").arg(a))
                    if (sessionLibrary.filtered)
                        t += "  ·  " + qsTr("%1 no filtro").arg(sessionLibrary.shownCount)
                    return t + "  ·  " + (session.demonstration ? I18n.originDemo : I18n.originLive)
                }
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignBaseline
            }
            GeometricButton { text: qsTr("Capture Hub"); compact: true; onActivated: session.setOverlay("hub") }
            GeometricButton { text: I18n.close; compact: true; onActivated: root.close() }
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.space8
            Field {
                id: search
                width: Math.max(220, Math.min(420, root.width * 0.3))
                height: 32
                placeholder: qsTr("Buscar sessões")
                text: sessionLibrary.query
                onEdited: sessionLibrary.query = text
            }
            Choice {
                label: qsTr("Aplicação")
                value: sessionLibrary.application
                options: [{ id: "", name: qsTr("Todas") }].concat(sessionLibrary.applicationFilters)
                onPicked: id => sessionLibrary.application = id
            }
            Choice {
                label: qsTr("Período")
                value: sessionLibrary.period
                options: [{ id: "all", name: qsTr("Todo") }, { id: "today", name: qsTr("Hoje") },
                          { id: "week", name: qsTr("7 dias") }, { id: "month", name: qsTr("30 dias") }]
                onPicked: id => sessionLibrary.period = id
            }
            Choice {
                label: qsTr("Mostrar")
                value: sessionLibrary.scope
                options: [{ id: "all", name: qsTr("Todas") }, { id: "frames", name: qsTr("Com frames") },
                          { id: "noframes", name: qsTr("Sem frames") }, { id: "completed", name: qsTr("Concluídas") },
                          { id: "interrupted", name: qsTr("Interrompidas") },
                          { id: "unassociated", name: qsTr("Não associadas") },
                          { id: "system", name: qsTr("Sessões de sistema") }]
                onPicked: id => sessionLibrary.scope = id
            }
            Choice {
                label: qsTr("Ordem")
                value: sessionLibrary.sort
                // Desempenho só ordena dentro de uma aplicação: não há ranking entre jogos.
                options: [{ id: "recent", name: qsTr("Mais recentes") }, { id: "oldest", name: qsTr("Mais antigas") },
                          { id: "name", name: qsTr("Nome") }, { id: "duration", name: qsTr("Duração") }]
                         .concat(sessionLibrary.application ? [{ id: "fps", name: qsTr("FPS médio") }] : [])
                onPicked: id => sessionLibrary.sort = id
            }
            GeometricButton {
                visible: sessionLibrary.filtered
                text: qsTr("Limpar filtros")
                compact: true
                onActivated: { sessionLibrary.clearFilters(); search.text = "" }
            }
        }

        Text {
            visible: text.length > 0
            text: sessionLibrary.error
            color: Theme.warning
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }

        // --- corpo ----------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.space12

            GeometricPanel {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 420
                cut: 14
                padding: Theme.space8

                ListView {
                    id: list
                    anchors.fill: parent
                    clip: true
                    model: sessionLibrary
                    boundsBehavior: Flickable.StopAtBounds
                    cacheBuffer: 240
                    keyNavigationEnabled: true
                    highlightMoveDuration: 0
                    activeFocusOnTab: true
                    ScrollBar.vertical: ScrollBar {
                        policy: list.contentHeight > list.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    }
                    Accessible.name: qsTr("Sessões por aplicação")
                    readonly property bool wide: width >= 640
                    readonly property bool roomy: width >= 760

                    function activate(type, key) {
                        if (type === "group") sessionLibrary.toggleGroup(key)
                        else sessionLibrary.select(key)
                    }
                    Keys.onReturnPressed: if (currentItem) activate(currentItem.type, currentItem.key)
                    Keys.onSpacePressed: {
                        if (!currentItem) return
                        if (currentItem.type === "group") sessionLibrary.toggleGroup(currentItem.key)
                        else sessionLibrary.toggleMark(currentItem.key)
                    }

                    delegate: Loader {
                        id: slot
                        required property string type
                        required property string key
                        required property var row
                        required property int index
                        readonly property bool focused: ListView.isCurrentItem && list.activeFocus
                        width: ListView.view.width - (list.contentHeight > list.height ? Theme.space12 : 0)
                        height: type === "group" ? 68 : 58
                        sourceComponent: type === "group" ? groupRow : sessionRow
                    }
                }

                Column {
                    visible: sessionLibrary.loaded && list.count === 0
                    anchors.centerIn: parent
                    width: Math.min(parent.width - Theme.space32, 420)
                    spacing: Theme.space8
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: sessionLibrary.sessionCount === 0 ? qsTr("Nenhuma sessão gravada")
                                                                : qsTr("Nenhuma sessão no filtro")
                        color: Theme.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: Theme.subtitle
                        font.capitalization: Font.AllUppercase
                        wrapMode: Text.Wrap
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: sessionLibrary.sessionCount === 0
                              ? (session.exclusive ? qsTr("Use Gravar para iniciar.") : "")
                              : qsTr("Ajuste a busca ou limpe os filtros.")
                        color: Theme.textSecondary
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.body
                        wrapMode: Text.Wrap
                    }
                }
                Caption {
                    visible: !sessionLibrary.loaded
                    anchors.centerIn: parent
                    text: qsTr("Carregando sessões")
                }
            }

            // --- painel contextual --------------------------------------------
            GeometricPanel {
                Layout.preferredWidth: root.panelWidth
                Layout.minimumWidth: 360
                Layout.fillHeight: true
                cut: 14
                padding: Theme.space16

                Column {
                    visible: !root.hasDetail && root.mode !== "associate"
                    anchors.centerIn: parent
                    width: parent.width - Theme.space32
                    spacing: Theme.space8
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Nenhuma sessão em inspeção")
                        color: Theme.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: Theme.subtitle
                        font.capitalization: Font.AllUppercase
                        wrapMode: Text.Wrap
                    }
                    Caption {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        visible: sessionLibrary.markedCount > 0
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        text: sessionLibrary.markedCount === 1
                              ? qsTr("1 marcada para comparação.")
                              : qsTr("%1 marcadas para comparação.").arg(sessionLibrary.markedCount)
                    }

                }

                Flickable {
                    id: scroll
                    objectName: "sessionLibraryDetail"
                    anchors.fill: parent
                    visible: root.hasDetail || root.mode === "associate"
                    clip: true
                    contentWidth: width
                    contentHeight: stack.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {
                        policy: scroll.contentHeight > scroll.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    }

                    ColumnLayout {
                        id: stack
                        width: scroll.width - (scroll.contentHeight > scroll.height ? Theme.space12 : 0)
                        spacing: Theme.space8

                        Text {
                            visible: root.hasDetail && root.mode !== "associate"
                            text: root.detail.title || ""
                            color: Theme.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: 26
                            font.capitalization: Font.AllUppercase
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }

                        // ---- detalhe ----
                        ColumnLayout {
                            visible: root.mode === "detail" && root.hasDetail
                            Layout.fillWidth: true
                            spacing: Theme.space8

                            Caption {
                                text: [root.detail.state, root.detail.started, root.detail.recorded].filter(Boolean).join(" · ")
                                color: root.detail.stateKind === "completed" ? Theme.textSecondary : Theme.warning
                                Layout.fillWidth: true
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: Theme.space8
                                GeometricButton { text: qsTr("Reproduzir"); compact: true; onActivated: session.openReplay(root.detail.id) }
                                GeometricButton {
                                    text: qsTr("Frame Trace"); compact: true; enabled: !!root.detail.frames
                                    onActivated: { frameTrace.setSource(root.detail.id); session.setOverlay("frames") }
                                }
                                GeometricButton {
                                    text: qsTr("Associar"); compact: true; enabled: !!root.detail.canEdit
                                    onActivated: root.openAssociate([root.detail.id])
                                }
                            }
                            CollapsibleSection {
                                title: qsTr("Mais ações")
                                Flow {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: implicitHeight
                                    spacing: Theme.space8
                                    GeometricButton { text: qsTr("Editar"); compact: true; enabled: !!root.detail.canEdit; onActivated: root.mode = "edit" }
                                    GeometricButton { text: qsTr("Exportar"); compact: true; onActivated: exportDialog.open() }
                                    GeometricButton { text: I18n.remove; compact: true; enabled: !!root.detail.canDelete; onActivated: root.mode = "delete" }
                                }
                            }

                            SectionTitle { text: qsTr("Identificação") }
                            Repeater {
                                model: root.detail.apps || []
                                ColumnLayout {
                                    id: appRow
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: Theme.space4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: Theme.space8
                                        Caption {
                                            text: appRow.modelData.role
                                            Layout.preferredWidth: 148
                                            Layout.alignment: Qt.AlignTop
                                        }
                                        Text {
                                            text: appRow.modelData.name
                                            color: Theme.text
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.body
                                            wrapMode: Text.Wrap
                                            Layout.fillWidth: true
                                        }
                                    }
                                    // Ações numa linha própria: o nome nunca é truncado por elas.
                                    RowLayout {
                                        visible: !!root.detail.canEdit
                                        Layout.fillWidth: true
                                        spacing: Theme.space8
                                        Item { Layout.preferredWidth: 148 }
                                        GeometricButton {
                                            visible: !appRow.modelData.primary
                                            text: qsTr("Tornar principal"); compact: true
                                            onActivated: sessionLibrary.promote(root.detail.id, appRow.modelData.id)
                                        }
                                        GeometricButton {
                                            text: qsTr("Remover"); compact: true
                                            onActivated: sessionLibrary.removeApplication(root.detail.id, appRow.modelData.id)
                                        }
                                        Item { Layout.fillWidth: true }
                                    }
                                }
                            }
                            InfoRow {
                                visible: (root.detail.apps || []).length === 0
                                label: qsTr("Aplicação")
                                value: root.detail.groupKind === "system" ? qsTr("Sessão de sistema") : qsTr("Não associada")
                                known: false
                            }
                            InfoRow {
                                label: qsTr("Identidade")
                                value: root.detail.identity || ""
                                known: root.detail.identity !== qsTr("Desconhecida")
                            }
                            GeometricButton {
                                visible: !!root.detail.canRestore && !!root.detail.canEdit
                                text: qsTr("Restaurar identidade declarada"); compact: true
                                onActivated: sessionLibrary.restoreDeclared(root.detail.id)
                            }
                            Repeater {
                                model: root.detail.producers || []
                                InfoRow {
                                    required property var modelData
                                    label: qsTr("Processo")
                                    value: modelData.name + "  ·  PID " + modelData.pid
                                           + (modelData.declared ? "  ·  " + modelData.declared : "")
                                }
                            }
                            InfoRow { visible: !!root.detail.interrupt; label: qsTr("Interrupção"); value: root.detail.interrupt || "" }
                            InfoRow { visible: !!root.detail.tags; label: qsTr("Tags"); value: root.detail.tags || "" }
                            InfoRow { visible: !!root.detail.notes; label: qsTr("Observações"); value: root.detail.notes || "" }

                            SectionTitle {
                                text: qsTr("Desempenho")
                                note: root.detail.summary ? root.detail.summary.label : ""
                            }
                            Text {
                                visible: text.length > 0
                                text: (root.detail.summary || {}).reason || ""
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }
                            Repeater {
                                model: (root.detail.summary && root.detail.summary.streams) || []
                                GeometricButton {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    compact: true
                                    text: modelData.label
                                    checked: modelData.chosen
                                    enabled: !!root.detail.canEdit
                                    onActivated: sessionLibrary.chooseStream(root.detail.id, modelData.identity)
                                }
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                visible: !!root.detail.frames
                                columns: 3
                                columnSpacing: Theme.space8
                                rowSpacing: Theme.space8
                                uniformCellWidths: true
                                Repeater {
                                    model: (root.detail.summary && root.detail.summary.cards) || []
                                    Item {
                                        id: card
                                        required property var modelData
                                        Layout.fillWidth: true
                                        implicitHeight: 72
                                        ShapeFrame { anchors.fill: parent; cut: 8; fill: Theme.background; stroke: Theme.structure }
                                        Caption {
                                            x: Theme.space8; y: Theme.space8
                                            width: parent.width - Theme.space16
                                            text: card.modelData.label
                                        }
                                        Text {
                                            x: Theme.space8
                                            anchors.bottom: parent.bottom
                                            anchors.bottomMargin: Theme.space8
                                            width: parent.width - Theme.space16
                                            text: card.modelData.value
                                                  + (card.modelData.value !== "—" && card.modelData.unit ? " " + card.modelData.unit : "")
                                            color: card.modelData.value === "—" ? Theme.textSecondary : Theme.text
                                            font.family: Theme.fontMono
                                            font.pixelSize: 18
                                            fontSizeMode: Text.HorizontalFit
                                            minimumPixelSize: 13
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                            }
                            CollapsibleSection {
                                title: qsTr("Estatísticas avançadas")
                                Repeater {
                                    model: (root.detail.summary && root.detail.summary.rows) || []
                                    InfoRow {
                                        required property var modelData
                                        label: modelData.label
                                        value: modelData.value
                                        known: modelData.value !== "—"
                                    }
                                }
                                InfoRow {
                                    visible: !!(root.detail.summary || {}).method
                                    label: qsTr("Método")
                                    value: (root.detail.summary || {}).method || "—"
                                }
                                GeometricButton {
                                    text: qsTr("Recalcular"); compact: true
                                    enabled: !!root.detail.summary && root.detail.summary.status !== "processing"
                                    onActivated: sessionLibrary.recomputeSummary(root.detail.id)
                                }
                            }
                            CollapsibleSection {
                                title: qsTr("Ambiente completo")
                                Repeater {
                                    model: (root.detail.environment || []).filter(f => f.known)
                                    InfoRow { required property var modelData; label: modelData.label; value: modelData.value }
                                }
                                InfoRow { label: qsTr("GameMode ativo"); value: qsTr("Não observado"); known: false }
                                CollapsibleSection {
                                    title: qsTr("Campos desconhecidos")
                                    Caption {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        elide: Text.ElideNone
                                        text: (root.detail.environment || []).filter(f => !f.known).map(f => f.label).join(" · ") || "—"
                                    }
                                }
                            }
                            CollapsibleSection {
                                title: qsTr("Configuração gráfica")
                                Repeater {
                                    model: (root.detail.declared || []).filter(f => f.value)
                                    InfoRow { required property var modelData; label: modelData.label; value: modelData.value }
                                }
                                CollapsibleSection {
                                    title: qsTr("Campos não declarados")
                                    Caption {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        elide: Text.ElideNone
                                        text: (root.detail.declared || []).filter(f => !f.value).map(f => f.label).join(" · ") || "—"
                                    }
                                }
                            }
                            Item { implicitHeight: Theme.space8 }
                        }

                        // ---- edição ----
                        ColumnLayout {
                            id: editor
                            visible: root.mode === "edit" && root.hasDetail
                            Layout.fillWidth: true
                            spacing: Theme.space8

                            // Os campos são preenchidos uma vez ao abrir; não seguem o modelo enquanto se edita.
                            function load() {
                                nameField.text = root.detail.name || ""
                                tagsField.text = root.detail.tags || ""
                                notesField.text = root.detail.notes || ""
                                const d = root.detail.declared || []
                                for (let i = 0; i < declaredFields.count && i < d.length; ++i)
                                    declaredFields.itemAt(i).text = d[i].value || ""
                            }
                            function collect() {
                                const out = { name: nameField.text, tags: tagsField.text, notes: notesField.text }
                                for (let i = 0; i < declaredFields.count; ++i) {
                                    const f = declaredFields.itemAt(i)
                                    out[f.key] = f.text
                                }
                                return out
                            }

                            SectionTitle { text: qsTr("Identificação") }
                            Caption { text: qsTr("Nome"); Layout.fillWidth: true }
                            Field {
                                id: nameField
                                Layout.fillWidth: true
                                limit: 120
                                placeholder: root.detail.title || ""
                            }
                            Caption { text: qsTr("Tags"); Layout.fillWidth: true }
                            Field {
                                id: tagsField
                                Layout.fillWidth: true
                                limit: 300
                                placeholder: qsTr("Separadas por vírgula")
                            }
                            Caption { text: qsTr("Observações"); Layout.fillWidth: true }
                            Field {
                                id: notesField
                                Layout.fillWidth: true
                                limit: 2000
                                placeholder: qsTr("Opcional")
                            }

                            SectionTitle { text: qsTr("Configuração"); note: qsTr("Declarada pelo usuário") }
                            Repeater {
                                id: declaredFields
                                // Lista fixa de campos: não se refaz quando o modelo atualiza.
                                model: root.declaredKeys
                                ColumnLayout {
                                    required property var modelData
                                    readonly property string key: modelData.key
                                    property alias text: declaredInput.text
                                    Layout.fillWidth: true
                                    spacing: Theme.space4
                                    Caption { text: modelData.label; Layout.fillWidth: true }
                                    Field {
                                        id: declaredInput
                                        Layout.fillWidth: true
                                        limit: modelData.key === "notes" ? 2000 : 120
                                        placeholder: qsTr("Não declarado")
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: Theme.space8
                                spacing: Theme.space8
                                GeometricButton {
                                    text: I18n.save
                                    onActivated: if (sessionLibrary.saveMetadata(root.detail.id, editor.collect())) root.mode = "detail"
                                }
                                GeometricButton { text: I18n.cancel; onActivated: root.mode = "detail" }
                            }
                        }

                        // ---- associação ----
                        ColumnLayout {
                            visible: root.mode === "associate"
                            Layout.fillWidth: true
                            spacing: Theme.space8
                            readonly property bool single: root.targets.length === 1

                            Text {
                                text: qsTr("Associar aplicação")
                                color: Theme.text
                                font.family: Theme.fontDisplay
                                font.pixelSize: 26
                                font.capitalization: Font.AllUppercase
                                Layout.fillWidth: true
                            }
                            Text {
                                text: (root.targets.length === 1 ? qsTr("1 sessão") : qsTr("%1 sessões").arg(root.targets.length))

                                color: Theme.textSecondary
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.meta
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                            Field {
                                id: choiceFilter
                                Layout.fillWidth: true
                                placeholder: qsTr("Buscar aplicação")
                            }
                            GeometricButton {
                                visible: parent.single && (root.detail.apps || []).length > 0
                                text: qsTr("Adicionar como secundária"); compact: true
                                checked: root.asSecondary
                                onActivated: root.asSecondary = !root.asSecondary
                            }
                            Repeater {
                                model: root.mode === "associate"
                                       ? sessionLibrary.associationChoices(root.targets, choiceFilter.text) : []
                                Item {
                                    id: option
                                    required property var modelData
                                    Layout.fillWidth: true
                                    implicitHeight: 48
                                    activeFocusOnTab: true
                                    function choose() {
                                        const ok = root.asSecondary
                                                 ? sessionLibrary.addSecondary(root.targets[0], modelData.id)
                                                 : sessionLibrary.associate(root.targets, modelData.id)
                                        if (ok) root.mode = "detail"
                                    }
                                    Keys.onReturnPressed: choose()
                                    ShapeFrame {
                                        anchors.fill: parent
                                        cut: 6
                                        fill: optionHit.containsMouse ? Theme.hover : Theme.background
                                        stroke: option.activeFocus ? Theme.focus : Theme.structure
                                    }
                                    Text {
                                        x: Theme.space12; y: 6
                                        width: parent.width - Theme.space24
                                        text: option.modelData.name
                                        color: Theme.text
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.body
                                        elide: Text.ElideRight
                                    }
                                    Caption {
                                        x: Theme.space12
                                        anchors.bottom: parent.bottom
                                        anchors.bottomMargin: 6
                                        width: parent.width - Theme.space24
                                        text: option.modelData.origin + (option.modelData.reason ? "  ·  " + option.modelData.reason : "")
                                        color: option.modelData.reason ? Theme.accent : Theme.textSecondary
                                    }
                                    MouseArea {
                                        id: optionHit
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: option.choose()
                                    }
                                }
                            }
                            Caption {
                                visible: captureHub.applications.length === 0
                                text: qsTr("Nenhuma aplicação encontrada.")
                                Layout.fillWidth: true
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: Theme.space8
                                spacing: Theme.space8
                                GeometricButton {
                                    text: qsTr("Manter sem associação"); compact: true
                                    onActivated: if (sessionLibrary.dissociate(root.targets)) root.mode = "detail"
                                }
                                GeometricButton { text: I18n.cancel; compact: true; onActivated: root.mode = "detail" }
                            }
                        }

                        // ---- exclusão ----
                        ColumnLayout {
                            visible: root.mode === "delete" && root.hasDetail
                            Layout.fillWidth: true
                            spacing: Theme.space12
                            SectionTitle { text: qsTr("Excluir sessão") }
                            Text {
                                text: qsTr("Excluir “%1”, gravada em %2 (%3)?").arg(root.detail.title || "")
                                          .arg(root.detail.started || "").arg(root.detail.recorded || "")
                                color: Theme.text
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.body
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                            Text {
                                text: qsTr("A exclusão não pode ser desfeita.")
                                color: Theme.warning
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.meta
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                            RowLayout {
                                spacing: Theme.space8
                                GeometricButton {
                                    text: qsTr("Excluir")
                                    onActivated: { sessionLibrary.remove(root.detail.id); root.mode = "detail" }
                                }
                                GeometricButton { text: I18n.cancel; onActivated: root.mode = "detail" }
                            }
                        }
                    }
                }
            }
        }

        // --- Selection Dock: só existe com sessões marcadas -----------------
        GeometricPanel {
            visible: sessionLibrary.markedCount > 0
            Layout.fillWidth: true
            Layout.preferredHeight: dock.implicitHeight + Theme.space16
            cut: 10
            padding: Theme.space8
            stroke: Theme.contrast

            RowLayout {
                id: dock
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space8
                Caption {
                    Layout.minimumWidth: implicitWidth
                    text: (sessionLibrary.markedCount === 1 ? qsTr("1 marcada")
                                                             : qsTr("%1 marcadas").arg(sessionLibrary.markedCount))
                          + (sessionLibrary.hiddenMarked > 0
                             ? "  ·  " + (sessionLibrary.hiddenMarked === 1 ? qsTr("1 oculta pelos filtros")
                                          : qsTr("%1 ocultas pelos filtros").arg(sessionLibrary.hiddenMarked)) : "")
                    color: Theme.text
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.space4
                    Repeater {
                        model: sessionLibrary.marked
                        Item {
                            id: chip
                            required property var modelData
                            readonly property bool isReference: modelData.reference && sessionLibrary.markedCount > 1
                            width: Math.min(chipText.implicitWidth + Theme.space24, 280)
                            height: 32
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: modelData.title
                            Accessible.description: qsTr("Definir como sessão de referência")
                            Keys.onReturnPressed: sessionLibrary.setReference(modelData.id)
                            ShapeFrame {
                                anchors.fill: parent
                                cut: 6
                                fill: chipHit.containsMouse ? Theme.hover : Theme.surface
                                stroke: chip.activeFocus ? Theme.focus : (chip.isReference ? Theme.accent : Theme.structure)
                            }
                            Text {
                                id: chipText
                                anchors.fill: parent
                                anchors.leftMargin: Theme.space12
                                anchors.rightMargin: Theme.space12
                                verticalAlignment: Text.AlignVCenter
                                text: (chip.isReference ? qsTr("REF · ") : "") + chip.modelData.title
                                      + (chip.modelData.hidden ? qsTr(" · oculta") : "")
                                color: Theme.text
                                font.family: Theme.fontUi
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            MouseArea {
                                id: chipHit
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: sessionLibrary.setReference(chip.modelData.id)
                            }
                        }
                    }
                }
                GeometricButton {
                    visible: sessionLibrary.markedCount >= 2
                    text: qsTr("Comparar"); compact: true
                    onActivated: sessionLibrary.compareMarked()
                }
                GeometricButton {
                    text: qsTr("Associar"); compact: true
                    enabled: sessionLibrary.ready && sessionLibrary.writable
                    onActivated: root.openAssociate(sessionLibrary.marked.map(m => m.id))
                }
                GeometricButton { text: I18n.clear; compact: true; onActivated: sessionLibrary.clearMarks() }
            }
        }
    }

    // --- linhas da biblioteca ----------------------------------------------
    Component {
        id: groupRow
        Item {
            id: group
            readonly property var row: parent ? parent.row : ({})
            readonly property bool focused: parent ? parent.focused : false
            Rectangle {
                anchors.fill: parent
                anchors.topMargin: 6
                color: groupHit.containsMouse ? Theme.hover : Theme.background
                border.width: group.focused ? 1 : 0
                border.color: Theme.focus
            }
            Rectangle { x: 0; y: 6; width: 3; height: parent.height - 6; color: Theme.accent }
            Item {
                id: art
                x: Theme.space12; y: 6 + (parent.height - 6 - height) / 2
                width: 96; height: 45
                clip: true
                // Retângulos simples: formas vetoriais não são recortadas pela lista
                // no renderizador por software.
                Rectangle {
                    anchors.fill: parent
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.structure
                }
                Rectangle {
                    visible: cover.status !== Image.Ready
                    anchors.centerIn: parent
                    width: 14; height: 14
                    rotation: 45
                    color: "transparent"
                    border.width: 1
                    border.color: Theme.structure
                }
                Image {
                    id: cover
                    anchors.fill: parent
                    anchors.margins: 1
                    source: group.row.artwork || ""
                    visible: status === Image.Ready
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.width: 192
                    sourceSize.height: 90
                }
            }
            Text {
                id: groupName
                anchors.left: art.right
                anchors.leftMargin: Theme.space12
                anchors.right: groupTools.left
                anchors.rightMargin: Theme.space8
                y: 12
                text: group.row.name || ""
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: 22
                font.capitalization: Font.AllUppercase
                elide: Text.ElideRight
            }
            Caption {
                anchors.left: groupName.left
                anchors.right: groupName.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                text: (group.row.origin ? group.row.origin + "  ·  " : "")
                      + (group.row.count === 1 ? qsTr("1 sessão") : qsTr("%1 sessões").arg(group.row.count))
                      + "  ·  " + qsTr("mais recente %1").arg(group.row.latest || "")
            }
            MouseArea {
                id: groupHit
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: { list.currentIndex = group.parent.index; list.forceActiveFocus(); sessionLibrary.toggleGroup(group.row.key) }
            }
            Row {
                id: groupTools
                anchors.right: parent.right
                anchors.rightMargin: Theme.space8
                y: 6 + (parent.height - 6 - height) / 2
                spacing: Theme.space8
                GeometricButton {
                    visible: !!group.row.installed
                    text: qsTr("Captura"); compact: true
                    Accessible.description: qsTr("Abre a configuração de captura desta aplicação")
                    onActivated: { captureHub.select(group.row.appId); session.setOverlay("hub") }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 20
                    horizontalAlignment: Text.AlignHCenter
                    text: group.row.expanded ? "−" : "+"
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: 18
                }
            }
        }
    }

    Component {
        id: sessionRow
        Item {
            id: entry
            readonly property var row: parent ? parent.row : ({})
            readonly property string key: parent ? parent.key : ""
            readonly property bool focused: parent ? parent.focused : false
            readonly property var summary: row.summary || ({})
            readonly property string status: summary.status || ""
            // Resumo pedido enquanto a linha está visível; largado ao sair.
            // O pedido altera a própria linha, por isso sai do ciclo de avaliação atual.
            function ask() { if (status === "pending") sessionLibrary.requestSummary(key) }
            onStatusChanged: Qt.callLater(ask)
            Component.onCompleted: Qt.callLater(ask)
            Component.onDestruction: sessionLibrary.releaseSummary(key)

            Rectangle {
                anchors.fill: parent
                color: entry.row.current ? Theme.hover : (entryHit.containsMouse ? Theme.hover : Theme.surface)
                border.width: entry.focused ? 1 : 0
                border.color: Theme.focus
            }
            Rectangle { visible: !!entry.row.current; width: 3; height: parent.height; color: Theme.accent }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: Theme.hairline; color: Theme.grid }

            MouseArea {
                id: entryHit
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: { list.currentIndex = entry.parent.index; list.forceActiveFocus(); sessionLibrary.select(entry.key) }
            }

            Item {
                id: mark
                x: Theme.space12
                anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22
                Accessible.role: Accessible.CheckBox
                Accessible.name: qsTr("Marcar para comparação")
                Accessible.checked: !!entry.row.marked
                Rectangle {
                    anchors.fill: parent
                    color: entry.row.marked ? Theme.accent : Theme.surface
                    border.width: 1
                    border.color: entry.row.marked ? Theme.accent
                                  : (markHit.containsMouse ? Theme.contrast : Theme.structure)
                }
                Rectangle {
                    visible: !!entry.row.marked
                    anchors.centerIn: parent
                    width: 8; height: 8
                    rotation: 45
                    color: Theme.surface
                }
                MouseArea {
                    id: markHit
                    anchors.fill: parent
                    anchors.margins: -8
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: sessionLibrary.toggleMark(entry.key)
                }
            }

            Text {
                id: entryTitle
                anchors.left: mark.right
                anchors.leftMargin: Theme.space12
                anchors.right: indicators.left
                anchors.rightMargin: Theme.space12
                y: 8
                text: (entry.row.reference ? qsTr("REF · ") : "") + (entry.row.title || "")
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: 19
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Caption {
                anchors.left: entryTitle.left
                anchors.right: entryTitle.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                font.capitalization: Font.MixedCase
                text: [entry.row.date, entry.row.duration, entry.row.state, entry.row.apps].filter(Boolean).join(" · ")
                color: entry.row.stateKind === "completed" ? Theme.textSecondary : Theme.warning
            }

            Row {
                id: indicators
                anchors.right: parent.right
                anchors.rightMargin: Theme.space12
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space12
                readonly property bool numeric: entry.status === "exact" || entry.status === "limited"
                                                || entry.status === "partial"
                Repeater {
                    model: indicators.numeric
                           ? [{ l: qsTr("FPS médio"), v: entry.summary.fps, show: true },
                              { l: qsTr("1% Low"), v: entry.summary.low1, show: list.wide },
                              { l: qsTr("P99 ms"), v: entry.summary.p99, show: list.roomy }]
                           : []
                    Column {
                        required property var modelData
                        visible: modelData.show
                        width: 76
                        spacing: 2
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignRight
                            text: modelData.v
                            color: modelData.v === "—" ? Theme.textSecondary : Theme.text
                            font.family: Theme.fontMono
                            font.pixelSize: 15
                        }
                        Caption { width: parent.width; horizontalAlignment: Text.AlignRight; text: modelData.l }
                    }
                }
                Caption {
                    visible: !indicators.numeric || entry.status !== "exact"
                    anchors.verticalCenter: parent.verticalCenter
                    width: indicators.numeric ? 76 : 150
                    horizontalAlignment: Text.AlignRight
                    text: entry.summary.label || ""
                    color: entry.status === "needs_stream" || entry.status === "limited" || entry.status === "partial"
                           ? Theme.warning : Theme.textSecondary
                }
            }
        }
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Exportar sessão")
        fileMode: FileDialog.SaveFile
        nameFilters: ["CSV (*.csv)", "JSON (*.json)"]
        defaultSuffix: selectedNameFilter.index === 1 ? "json" : "csv"
        onAccepted: {
            const path = root.localPath(selectedFile)
            // A janela de arquivos já confirmou a substituição de um arquivo existente.
            if (path.toLowerCase().endsWith(".json")) session.exportJson(root.detail.id, path, true)
            else session.exportCsv(root.detail.id, path, true)
        }
    }
}
