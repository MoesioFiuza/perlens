import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import PerfLens

// Geometria explícita em toda a página: o conteúdo nunca é ancorado ao
// contentor interno de GeometricFrame, cuja altura deriva dos próprios filhos.
Item {
    id: root
    anchors.fill: parent

    readonly property var app: captureHub.selected
    readonly property bool hasApp: !!app.id
    readonly property bool narrow: width < 900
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
                    cellHeight: Math.round(coverWidth * 1.5) + 110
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
                                    width: parent.width
                                    height: cell.modelData.portrait ? parent.height : Math.round(width * 215 / 460)
                                    source: cell.modelData.artwork
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    sourceSize.width: 320
                                    sourceSize.height: 480
                                    visible: status === Image.Ready
                                    onStatusChanged: if (status === Image.Error)
                                        console.warn("Capture Hub: artwork ilegível", source)
                                }

                                // Fallback intencional: diagonais e nome legível.
                                Item {
                                    visible: !(art.visible && cell.modelData.portrait)
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.top: art.visible ? art.bottom : parent.top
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
                                    Text {
                                        anchors.fill: parent
                                        anchors.margins: Theme.space16
                                        anchors.topMargin: Theme.space24 + 4
                                        text: cell.modelData.name
                                        color: Theme.text
                                        font.family: Theme.fontDisplay
                                        font.pixelSize: 24
                                        fontSizeMode: Text.Fit
                                        minimumPixelSize: 16
                                        font.capitalization: Font.AllUppercase
                                        wrapMode: Text.Wrap
                                        elide: Text.ElideRight
                                        lineHeight: 0.95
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
                                anchors.top: title.bottom
                                anchors.topMargin: Theme.space4
                                width: parent.width - (cell.chosen ? 28 : 0)
                                height: 16
                                text: cell.modelData.origin + " · "
                                      + (cell.modelData.component ? cell.modelData.kind : cell.modelData.state)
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

                        Rectangle {
                            visible: root.hasApp && banner.status === Image.Ready
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.round(width * 215 / 460)
                            color: Theme.background
                            clip: true
                            Image {
                                id: banner
                                anchors.fill: parent
                                source: root.app.header || ""
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                sourceSize.width: 460
                                sourceSize.height: 215
                            }
                        }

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
                            text: (root.app.origin || "") + " · " + (root.app.kind || "")
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.meta
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            visible: root.history > 0
                            Layout.fillWidth: true
                            spacing: Theme.space12
                            Label {
                                text: root.history === 1 ? qsTr("1 sessão gravada")
                                                         : qsTr("%1 sessões gravadas").arg(root.history)
                            }
                            GeometricButton {
                                text: qsTr("Histórico")
                                compact: true
                                Accessible.description: qsTr("Abre as sessões desta aplicação na Session Library")
                                onActivated: {
                                    sessionLibrary.showApplication(root.app.id)
                                    session.setOverlay("library")
                                }
                            }
                        }

                        Rule { visible: root.hasApp; Layout.topMargin: Theme.space4 }

                        RowLayout {
                            visible: root.hasApp
                            Layout.fillWidth: true
                            spacing: Theme.space12
                            Label { text: qsTr("Perfil de coleta") }
                            Text {
                                text: settings.graphicProfile ? qsTr("Gráfico") : qsTr("Padrão")
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                            }
                        }
                        RowLayout {
                            visible: root.hasApp
                            Layout.fillWidth: true
                            spacing: Theme.space12
                            Label { text: qsTr("GameMode") }
                            GeometricButton {
                                text: root.app.gamemode ? qsTr("Incluído") : qsTr("Não incluído")
                                compact: true
                                checked: !!root.app.gamemode
                                Layout.preferredWidth: 168
                                onActivated: captureHub.setGamemode(!root.app.gamemode)
                            }
                        }

                        Label {
                            visible: root.hasApp
                            text: qsTr("Opções de inicialização")
                            Layout.topMargin: Theme.space4
                        }
                        Field {
                            id: options
                            visible: root.hasApp
                            Layout.fillWidth: true
                            mono: true
                            placeholder: qsTr("Nenhuma")
                            onCommitted: captureHub.setLaunchOptions(text)
                        }
                        Text {
                            visible: root.hasApp && !!root.app.warning
                            text: root.app.warning || ""
                            color: Theme.warning
                            font.family: Theme.fontUi
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }

                        Label {
                            visible: root.hasApp
                            text: qsTr("Comando permanente")
                            Layout.topMargin: Theme.space4
                        }
                        Item {
                            visible: root.hasApp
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
                                Accessible.name: qsTr("Comando permanente")
                            }
                        }
                        RowLayout {
                            visible: root.hasApp
                            Layout.fillWidth: true
                            spacing: Theme.space8
                            GeometricButton {
                                text: captureHub.copied || qsTr("Copiar comando")
                                checked: !!captureHub.copied
                                Layout.preferredWidth: 184
                                onActivated: captureHub.copyCommand()
                            }
                            GeometricButton {
                                text: qsTr("Frame Trace")
                                onActivated: session.setOverlay("frames")
                            }
                            Item { Layout.fillWidth: true }
                        }
                        Text {
                            visible: root.hasApp
                            text: root.app.origin === "Steam"
                                  ? qsTr("Steam › Propriedades › Opções de inicialização.")
                                  : qsTr("Execute no terminal.")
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

                        Rule { Layout.topMargin: Theme.space8 }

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
                                ToolTip.text: qsTr("O receptor não iniciou. Consulte o log.")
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
