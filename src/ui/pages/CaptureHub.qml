import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

// Geometria explícita em toda a página: o conteúdo nunca é ancorado ao
// contentor interno de GeometricFrame, cuja altura deriva dos próprios filhos.
Item {
    id: root
    anchors.fill: parent

    readonly property var app: captureHub.selected
    readonly property bool hasApp: !!app.id
    readonly property bool narrow: width < 900
    property bool setupOpen: false
    property bool diagOpen: false
    property bool integrationOpen: false
    // Sessões gravadas da aplicação selecionada, pela mesma identidade persistente.
    readonly property int history: {
        sessionLibrary.sessionCount
        return hasApp ? sessionLibrary.sessionsOf(app.id) : 0
    }

    component Field: Item {
        id: field
        property alias text: input.text
        property string placeholder: ""
        property bool mono: false
        signal edited()
        signal committed()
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
            font.family: field.mono ? Theme.fontMono : Theme.fontUi
            font.pixelSize: field.mono ? 13 : Theme.body
            Accessible.name: field.placeholder
            onTextEdited: field.edited()
            onEditingFinished: field.committed()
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

    component Label: Text {
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
        elide: Text.ElideRight
        Layout.fillWidth: true
    }

    component Rule: Rectangle {
        Layout.fillWidth: true
        implicitHeight: Theme.hairline
        color: Theme.structure
    }

    component Fact: RowLayout {
        id: fact
        property string label: ""
        property string value: ""
        property bool show: true
        visible: fact.show && root.hasApp
        Layout.fillWidth: true
        spacing: Theme.space12
        Label {
            text: fact.label
            Layout.preferredWidth: 148
            Layout.fillWidth: false
            Layout.alignment: Qt.AlignTop
        }
        Text {
            text: fact.value.length ? fact.value : "—"
            color: Theme.text
            font.family: Theme.fontMono
            font.pixelSize: 13
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.background
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space12

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space12
            Text {
                text: qsTr("Capture Hub")
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: 28
                font.capitalization: Font.AllUppercase
            }
            Text {
                text: captureHub.status
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignBaseline
            }
            GeometricButton {
                text: qsTr("Atualizar")
                compact: true
                enabled: !captureHub.busy
                onActivated: captureHub.refresh()
            }
            GeometricButton { text: I18n.close; compact: true; onActivated: session.setOverlay("") }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8
            Field {
                Layout.fillWidth: true
                placeholder: qsTr("Busca")
                text: captureHub.query
                onEdited: captureHub.query = text
            }
            GeometricButton {
                visible: captureHub.componentCount > 0
                text: qsTr("Componentes")
                compact: true
                checked: captureHub.showComponents
                Accessible.description: qsTr("Mostra runtimes e redistribuíveis")
                onActivated: captureHub.showComponents = !captureHub.showComponents
            }
            GeometricButton {
                text: qsTr("Adicionar")
                compact: true
                onActivated: nativeDialog.open()
            }
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: root.narrow ? 1 : 2
            columnSpacing: Theme.space16
            rowSpacing: Theme.space12

            Item {
                id: library
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 200
                Layout.minimumHeight: 200

                GridView {
                    id: grid
                    anchors.fill: parent
                    clip: true
                    readonly property int usable: Math.max(160, width - Theme.space12)
                    readonly property int columns: Math.max(1, Math.floor(usable / 196))
                    readonly property int coverWidth: cellWidth - 36
                    cellWidth: Math.min(260, Math.floor(usable / columns))
                    cellHeight: Math.round(coverWidth * 1.5) + 130
                    model: captureHub.applications
                    boundsBehavior: Flickable.StopAtBounds
                    cacheBuffer: cellHeight
                    activeFocusOnTab: true
                    keyNavigationEnabled: true
                    currentIndex: -1
                    Keys.onReturnPressed: if (currentItem) currentItem.choose()
                    Keys.onSpacePressed: if (currentItem) currentItem.choose()
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Item {
                        id: cell
                        required property var modelData
                        required property int index
                        readonly property bool chosen: root.app.id === modelData.id
                        readonly property bool focused: grid.activeFocus && GridView.isCurrentItem
                        width: grid.cellWidth
                        height: grid.cellHeight
                        function choose() {
                            grid.currentIndex = index
                            captureHub.select(modelData.id)
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.name
                        Accessible.description: modelData.origin + ", " + modelData.state
                        Accessible.onPressAction: choose()

                        ShapeFrame {
                            id: card
                            anchors.fill: parent
                            anchors.margins: 6
                            cut: 12
                            fill: cell.chosen || hit.containsMouse ? Theme.hover : Theme.surface
                            stroke: cell.chosen ? Theme.accent : (cell.focused ? Theme.focus : Theme.structure)
                        }

                        // Margem interna igual ao corte: nada toca os cantos chanfrados.
                        Item {
                            id: body
                            anchors.fill: card
                            anchors.margins: 12

                            Rectangle {
                                id: cover
                                width: parent.width
                                height: Math.round(width * 1.5)
                                color: Theme.background
                                clip: true

                                Image {
                                    id: art
                                    anchors.fill: parent
                                    source: cell.modelData.artwork
                                    fillMode: implicitHeight > implicitWidth ? Image.PreserveAspectCrop
                                                                            : Image.PreserveAspectFit
                                    asynchronous: true
                                    sourceSize.width: 480
                                    sourceSize.height: 480
                                    visible: status === Image.Ready
                                    onStatusChanged: if (status === Image.Error)
                                        console.warn("Capture Hub: artwork ilegível", source)
                                }

                                Item {
                                    visible: art.status !== Image.Ready
                                    anchors.fill: parent
                                    ShapeFrame {
                                        anchors.fill: parent
                                        anchors.margins: Theme.space8
                                        cut: 10
                                        fill: Theme.surface
                                        stroke: Theme.structure
                                        showDiagonals: true
                                    }
                                    Rectangle {
                                        x: Theme.space16
                                        y: Theme.space16
                                        width: 20
                                        height: 3
                                        color: Theme.accent
                                    }
                                }
                            }

                            Text {
                                id: title
                                anchors.top: cover.bottom
                                anchors.topMargin: Theme.space8
                                width: parent.width
                                height: 44
                                clip: true
                                text: cell.modelData.name
                                color: Theme.text
                                font.family: Theme.fontDisplay
                                font.pixelSize: 18
                                font.capitalization: Font.AllUppercase
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                            Text {
                                id: storeLine
                                anchors.top: title.bottom
                                anchors.topMargin: Theme.space4
                                width: parent.width - (cell.chosen ? 28 : 0)
                                height: 16
                                text: cell.modelData.origin
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                                elide: Text.ElideRight
                            }
                            Text {
                                anchors.top: storeLine.bottom
                                anchors.topMargin: 2
                                width: parent.width - (cell.chosen ? 28 : 0)
                                height: 16
                                text: cell.modelData.component ? cell.modelData.kind : cell.modelData.state
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                visible: cell.chosen
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 6
                                width: 20
                                height: 3
                                color: Theme.accent
                            }
                        }

                        MouseArea {
                            id: hit
                            anchors.fill: card
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                grid.forceActiveFocus()
                                cell.choose()
                            }
                        }
                        ToolTip.visible: hit.containsMouse && title.truncated
                        ToolTip.delay: 500
                        ToolTip.text: modelData.name
                    }
                }

                Column {
                    visible: grid.count === 0
                    anchors.centerIn: parent
                    width: Math.min(parent.width - Theme.space32, 360)
                    spacing: Theme.space8
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: captureHub.busy ? qsTr("Procurando aplicações")
                              : captureHub.query ? qsTr("Sem resultados")
                              : qsTr("Nenhuma aplicação detectada")
                        color: Theme.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: Theme.subtitle
                        font.capitalization: Font.AllUppercase
                        wrapMode: Text.Wrap
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        visible: !captureHub.busy && !captureHub.query
                        text: qsTr("Adicione um executável manualmente.")
                        color: Theme.textSecondary
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.body
                        wrapMode: Text.Wrap
                    }
                }
            }

            Item {
                id: panel
                Layout.fillWidth: root.narrow
                Layout.fillHeight: !root.narrow
                Layout.preferredWidth: Math.max(360, Math.min(460, Math.round(root.width * 0.34)))
                Layout.minimumWidth: root.narrow ? 0 : 360
                Layout.preferredHeight: root.narrow ? Math.min(360, Math.round(root.height * 0.45)) : -1

                ShapeFrame {
                    anchors.fill: parent
                    cut: 14
                    fill: Theme.surface
                    stroke: Theme.structure
                }

                Flickable {
                    id: scroll
                    anchors.fill: parent
                    anchors.margins: Theme.space16
                    clip: true
                    contentWidth: width
                    contentHeight: details.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    ColumnLayout {
                        id: details
                        width: scroll.width - (scroll.contentHeight > scroll.height ? Theme.space12 : 0)
                        spacing: Theme.space8

                        Text {
                            text: root.hasApp ? root.app.name : qsTr("Selecione uma aplicação")
                            color: Theme.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: root.hasApp ? 26 : Theme.subtitle
                            font.capitalization: Font.AllUppercase
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: root.hasApp
                            text: {
                                if (root.app.originKind === "epic")
                                    return [root.app.store, root.app.launcher].filter(function (p) { return !!p }).join(" · ")
                                return root.app.origin || ""
                            }
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.meta
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: root.hasApp
                            text: root.app.state || ""
                            color: root.app.capturing ? Theme.accent : Theme.text
                            font.family: Theme.fontMono
                            font.pixelSize: 13
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: root.hasApp && !!root.app.runtime
                            text: root.app.runtime
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.meta
                            Layout.fillWidth: true
                        }

                        Rule { visible: root.hasApp; Layout.topMargin: Theme.space4 }

                        Fact {
                            show: root.hasApp && captureHub.capture.stream !== undefined
                            label: qsTr("FPS")
                            value: captureHub.capture.fps === undefined || captureHub.capture.fps === null
                                   ? "—" : qsTr("%1 FPS").arg(Format.number(captureHub.capture.fps, 1))
                        }
                        Fact {
                            show: root.hasApp && captureHub.capture.stream !== undefined
                            label: qsTr("Frametime")
                            value: captureHub.capture.frametime === undefined || captureHub.capture.frametime === null
                                   ? "—" : qsTr("%1 ms").arg(Format.number(captureHub.capture.frametime, 2))
                        }
                        Fact {
                            show: root.hasApp && captureHub.capture.stream !== undefined
                            label: qsTr("Duração")
                            value: captureHub.capture.duration === undefined || captureHub.capture.duration === null
                                   ? "—" : Format.duration(captureHub.capture.duration)
                        }
                        Fact {
                            show: root.hasApp && captureHub.capture.stream !== undefined
                            label: qsTr("Perdas")
                            value: captureHub.capture.losses === undefined ? "—" : Format.number(captureHub.capture.losses, 0)
                        }
                        ColumnLayout {
                            visible: root.hasApp && captureHub.capture.ambiguous === true
                            Layout.fillWidth: true
                            spacing: Theme.space4
                            Label { text: qsTr("Stream") }
                            Repeater {
                                model: captureHub.capture.streams || []
                                GeometricButton {
                                    required property var modelData
                                    required property int index
                                    text: modelData.label || qsTr("Stream %1").arg(index + 1)
                                    compact: true
                                    checked: index === captureHub.capture.streamIndex
                                    Layout.fillWidth: true
                                    onActivated: captureHub.selectStream(modelData.key)
                                }
                            }
                        }
                        Text {
                            visible: !!session.lastError && root.hasApp
                            text: session.lastError
                            color: Theme.warning
                            font.family: Theme.fontUi
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }

                        Fact {
                            show: root.app.originKind === "epic" && captureHub.heroic.supported
                            label: qsTr("Integração Heroic")
                            value: captureHub.busy ? qsTr("Verificando")
                                   : captureHub.heroic.current ? qsTr("Pronta")
                                   : captureHub.heroic.updateAvailable ? qsTr("Atualização disponível")
                                   : captureHub.heroic.present ? qsTr("Não verificada")
                                   : !captureHub.heroic.sourceAvailable ? qsTr("Indisponível")
                                   : qsTr("Pendente")
                            HoverHandler { id: heroicHover }
                            ToolTip.visible: heroicHover.hovered && !captureHub.busy && !captureHub.heroic.current
                            ToolTip.text: captureHub.heroic.detail || ""
                        }
                        RowLayout {
                            visible: root.hasApp && root.integrationOpen && root.app.originKind === "epic" && captureHub.heroic.supported
                            enabled: !captureHub.busy
                            Layout.fillWidth: true
                            spacing: Theme.space8
                            Item { Layout.preferredWidth: 148 }
                            GeometricButton {
                                visible: !captureHub.heroic.present && captureHub.heroic.sourceAvailable
                                text: qsTr("Instalar")
                                compact: true
                                onActivated: captureHub.installHeroic()
                            }
                            GeometricButton {
                                visible: captureHub.heroic.updateAvailable === true
                                text: qsTr("Atualizar")
                                compact: true
                                onActivated: captureHub.installHeroic()
                            }
                            GeometricButton {
                                visible: captureHub.heroic.present && !captureHub.heroic.current
                                text: qsTr("Reparar")
                                compact: true
                                onActivated: captureHub.repairHeroic()
                            }
                            GeometricButton {
                                visible: captureHub.heroic.present
                                text: qsTr("Remover")
                                compact: true
                                onActivated: captureHub.removeHeroic()
                            }
                            Item { Layout.fillWidth: true }
                        }

                        Fact {
                            show: root.app.originKind === "epic" && !!root.app.runtime
                            label: qsTr("Runtime")
                            value: root.app.runtime || ""
                        }
                        Fact {
                            show: root.app.originKind === "epic"
                            label: qsTr("GameMode")
                            value: root.app.gamemode ? qsTr("Configurado") : "—"
                        }
                        RowLayout {
                            visible: root.hasApp && root.app.originKind !== "epic"
                            Layout.fillWidth: true
                            spacing: Theme.space12
                            Label {
                                text: qsTr("GameMode")
                                Layout.preferredWidth: 148
                                Layout.fillWidth: false
                            }
                            GeometricButton {
                                text: root.app.gamemode ? qsTr("Incluído") : qsTr("Não incluído")
                                compact: true
                                checked: !!root.app.gamemode
                                Layout.preferredWidth: 168
                                onActivated: captureHub.setGamemode(!root.app.gamemode)
                            }
                            Item { Layout.fillWidth: true }
                        }
                        Fact {
                            show: root.app.originKind === "epic"
                            label: qsTr("Wrapper")
                            value: root.app.wrapperLabel || ""
                        }
                        Fact {
                            label: qsTr("Perfil de coleta")
                            value: settings.graphicProfile ? qsTr("Gráfico") : qsTr("Padrão")
                        }
                        Fact {
                            show: root.history > 0
                            label: qsTr("Sessões")
                            value: root.history === 1 ? qsTr("1 gravada") : qsTr("%1 gravadas").arg(root.history)
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.space12
                            Label { text: qsTr("Receptor") }
                            Rectangle {
                                implicitWidth: 8
                                implicitHeight: 8
                                color: captureHub.receiver.listening ? Theme.accent : Theme.structure
                            }
                            Text {
                                text: captureHub.receiver.listening ? qsTr("Disponível")
                                      : captureHub.receiver.supported ? qsTr("Indisponível")
                                      : qsTr("Não disponível neste build")
                                color: captureHub.receiver.error ? Theme.accent : Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                HoverHandler { id: receiverHover }
                                ToolTip.visible: receiverHover.hovered && !!captureHub.receiver.error
                                ToolTip.text: captureHub.receiver.error || qsTr("O receptor não iniciou.")
                            }
                        }

                        RowLayout {
                            visible: root.hasApp
                            Layout.fillWidth: true
                            spacing: Theme.space8
                            GeometricButton {
                                text: session.recorderState === "recording" ? qsTr("Gravando") : qsTr("Gravar")
                                compact: true
                                enabled: !!captureHub.capture.stream && session.recorderState !== "recording"
                                         && session.recorderState !== "paused"
                                onActivated: captureHub.startCaptureRecording()
                            }
                            GeometricButton {
                                text: qsTr("Frame Trace")
                                compact: true
                                onActivated: {
                                    if (captureHub.capture.stream)
                                        frameTrace.select(captureHub.capture.stream)
                                    session.setOverlay("frames")
                                }
                            }
                            GeometricButton {
                                visible: root.history > 0
                                text: qsTr("Histórico")
                                compact: true
                                Accessible.description: qsTr("Sessões desta aplicação")
                                onActivated: {
                                    sessionLibrary.showApplication(root.app.id)
                                    session.setOverlay("library")
                                }
                            }
                            Item { Layout.fillWidth: true }
                        }
                        RowLayout {
                            visible: root.hasApp
                            Layout.fillWidth: true
                            spacing: Theme.space8
                            GeometricButton {
                                text: qsTr("Inicialização")
                                compact: true
                                checked: root.setupOpen
                                onActivated: root.setupOpen = !root.setupOpen
                            }
                            GeometricButton {
                                visible: root.app.originKind === "epic"
                                text: qsTr("Integração")
                                compact: true
                                checked: root.integrationOpen
                                onActivated: root.integrationOpen = !root.integrationOpen
                            }
                            GeometricButton {
                                text: qsTr("Detalhes")
                                compact: true
                                checked: root.diagOpen
                                onActivated: root.diagOpen = !root.diagOpen
                            }
                            Item { Layout.fillWidth: true }
                        }

                        ColumnLayout {
                            visible: root.hasApp && root.setupOpen
                            Layout.fillWidth: true
                            spacing: Theme.space8

                            Label {
                                visible: root.app.originKind !== "epic"
                                text: qsTr("Opções de inicialização")
                            }
                            Field {
                                id: options
                                visible: root.app.originKind !== "epic"
                                Layout.fillWidth: true
                                mono: true
                                placeholder: qsTr("Nenhuma")
                                onCommitted: captureHub.setLaunchOptions(text)
                            }

                            Text {
                                visible: !!root.app.warning
                                text: root.app.warning || ""
                                color: Theme.warning
                                font.family: Theme.fontUi
                                font.pixelSize: 13
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }

                            Label {
                                visible: root.app.originKind === "epic"
                                text: qsTr("Ambiente")
                            }
                            Text {
                                visible: root.app.originKind === "epic"
                                text: root.app.envId || ""
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }
                            Label {
                                visible: root.app.originKind === "epic"
                                text: qsTr("Wrapper extra")
                            }
                            Text {
                                visible: root.app.originKind === "epic"
                                text: root.app.heroicRun || "—"
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }
                            Label {
                                visible: root.app.originKind === "epic" && !!root.app.wrapperLabel
                                text: qsTr("Wrapper configurado")
                            }
                            Text {
                                visible: root.app.originKind === "epic" && !!root.app.wrapperLabel
                                text: root.app.wrapperLabel
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                Layout.fillWidth: true
                            }

                            Item {
                                visible: root.app.originKind !== "epic"
                                Layout.fillWidth: true
                                implicitHeight: command.contentHeight + Theme.space12 * 2
                                ShapeFrame {
                                    anchors.fill: parent
                                    cut: 8
                                    fill: Theme.background
                                    stroke: Theme.structure
                                }
                                TextEdit {
                                    id: command
                                    x: Theme.space12
                                    y: Theme.space12
                                    width: parent.width - Theme.space12 * 2
                                    text: root.app.command || ""
                                    readOnly: true
                                    selectByMouse: true
                                    color: Theme.text
                                    selectionColor: Theme.accent
                                    selectedTextColor: Theme.surface
                                    wrapMode: TextEdit.WrapAnywhere
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    Accessible.name: qsTr("Inicialização")
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.space8
                                GeometricButton {
                                    visible: root.app.originKind !== "epic"
                                    text: captureHub.copied || qsTr("Copiar")
                                    checked: !!captureHub.copied
                                    Layout.preferredWidth: 120
                                    onActivated: captureHub.copyCommand()
                                }
                                GeometricButton {
                                    visible: root.app.originKind === "epic"
                                    text: captureHub.copied || qsTr("Copiar ambiente")
                                    checked: !!captureHub.copied
                                    Layout.preferredWidth: 168
                                    onActivated: captureHub.copyText(root.app.envId || "")
                                }
                                GeometricButton {
                                    visible: root.app.originKind === "epic" && !!(root.app.heroicRun)
                                    text: qsTr("Copiar wrapper")
                                    compact: true
                                    onActivated: captureHub.copyText(root.app.heroicRun || "")
                                }
                                Item { Layout.fillWidth: true }
                            }

                            Text {
                                text: root.app.originKind === "epic"
                                      ? qsTr("Wrapper extra: antes do já configurado.")
                                      : root.app.originKind === "steam"
                                      ? qsTr("Steam › Propriedades › Opções de inicialização.")
                                      : qsTr("Terminal.")
                                color: Theme.textSecondary
                                font.family: Theme.fontUi
                                font.pixelSize: 13
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                            Text {
                                visible: !captureHub.launcherStable
                                text: qsTr("Launcher local. O comando pode mudar.")
                                color: Theme.warning
                                font.family: Theme.fontUi
                                font.pixelSize: 13
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }

                        ColumnLayout {
                            visible: root.hasApp && root.diagOpen
                            Layout.fillWidth: true
                            spacing: Theme.space8
                            Label { text: qsTr("Diagnóstico") }
                            Fact {
                                label: qsTr("Manifesto")
                                value: captureHub.receiver.conventionalLayer ? qsTr("Encontrado") : qsTr("Ausente")
                            }
                            Fact {
                                label: qsTr("Biblioteca")
                                value: captureHub.receiver.conventionalLayer ? qsTr("Encontrada") : qsTr("Ausente")
                            }
                            Fact {
                                label: qsTr("Componentes")
                                value: captureHub.receiver.bundleCurrent ? qsTr("Coerentes")
                                      : captureHub.receiver.bundleStale ? qsTr("Divergentes")
                                      : captureHub.receiver.bundleDetail || "—"
                            }
                            Fact {
                                label: qsTr("Receptor")
                                value: captureHub.receiver.listening ? qsTr("Disponível") : qsTr("Indisponível")
                            }
                            Fact {
                                show: captureHub.diagnosis.socketAccessible !== undefined
                                label: qsTr("Socket")
                                value: captureHub.diagnosis.socketAccessible ? qsTr("Acessível") : qsTr("Inacessível")
                            }
                            Fact {
                                label: qsTr("Layer")
                                value: captureHub.capture.stream ? qsTr("Present observado") : qsTr("Sem evidência")
                            }
                            Fact {
                                label: qsTr("Identidade")
                                value: root.app.identityConfirmed ? qsTr("Confirmada") : qsTr("Desconhecida")
                            }
                            Fact {
                                show: captureHub.diagnosis.datagrams !== undefined
                                label: qsTr("Datagramas")
                                value: Format.number(captureHub.diagnosis.datagrams, 0)
                            }
                            Fact {
                                show: captureHub.diagnosis.accepted !== undefined
                                label: qsTr("Aceites")
                                value: Format.number(captureHub.diagnosis.accepted, 0)
                            }
                            Fact {
                                show: captureHub.diagnosis.rejected !== undefined
                                label: qsTr("Rejeitados")
                                value: Format.number(captureHub.diagnosis.rejected, 0)
                            }
                            Fact {
                                show: captureHub.diagnosis.losses !== undefined
                                label: qsTr("Perdas")
                                value: Format.number(captureHub.diagnosis.losses, 0)
                            }
                        }
                    }
                }
            }
        }
    }

    // O campo é editável; o valor só é reposto quando a seleção muda no modelo.
    function syncOptions() { options.text = root.app.launch || "" }
    Component.onCompleted: syncOptions()
    Connections {
        target: captureHub
        function onSelectedChanged() {
            root.setupOpen = false
            root.diagOpen = false
            root.integrationOpen = false
            root.syncOptions()
            scroll.contentY = Math.min(scroll.contentY, Math.max(0, scroll.contentHeight - scroll.height))
        }
    }

    FileDialog {
        id: nativeDialog
        title: qsTr("Executável")
        fileMode: FileDialog.OpenFile
        onAccepted: captureHub.addNative("", decodeURIComponent(selectedFile.toString().replace(/^file:\/\//, "")), "")
    }
}
