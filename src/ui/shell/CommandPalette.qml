import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    anchors.fill: parent
    visible: commands.paletteOpen
    z: 50

    Rectangle {
        anchors.fill: parent
        color: Theme.background
        MouseArea {
            anchors.fill: parent
            onClicked: commands.paletteOpen = false
        }
    }

    ShapeFrame {
        id: panel
        width: Math.min(560, parent.width - 48)
        height: Math.min(420, parent.height - 80)
        anchors.horizontalCenter: parent.horizontalCenter
        y: 72
        cut: 10
        fill: Theme.surface
        stroke: Theme.structure

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.space16
            spacing: Theme.space8

            Text {
                text: I18n.commandPalette
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                font.letterSpacing: 1.4
                font.capitalization: Font.AllUppercase
            }
            TextField {
                id: search
                Layout.fillWidth: true
                text: commands.query
                onTextChanged: commands.query = text
                placeholderText: I18n.search
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 13
                background: Rectangle { color: Theme.background; border.color: Theme.structure }
                Keys.onDownPressed: commands.moveHighlight(1)
                Keys.onUpPressed: commands.moveHighlight(-1)
                Keys.onReturnPressed: commands.executeHighlighted()
                Keys.onEscapePressed: commands.paletteOpen = false
            }
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: {
                    const src = commands.matches || []
                    const out = []
                    let last = ""
                    for (let i = 0; i < src.length; ++i) {
                        const cat = src[i].category || ""
                        if (cat !== last) {
                            out.push({ kind: "section", title: cat })
                            last = cat
                        }
                        out.push({
                            kind: "item",
                            matchIndex: i,
                            title: src[i].title,
                            id: src[i].id,
                            shortcut: src[i].shortcut
                        })
                    }
                    return out
                }
                delegate: Rectangle {
                    width: ListView.view.width
                    height: modelData.kind === "section" ? 22 : 30
                    color: modelData.kind === "item" && modelData.matchIndex === commands.highlight
                           ? Theme.accent : "transparent"
                    Text {
                        visible: modelData.kind === "section"
                        anchors.fill: parent
                        text: modelData.title || ""
                        color: Theme.accent
                        font.family: Theme.fontMono
                        font.pixelSize: 10
                        font.letterSpacing: 1.2
                        font.capitalization: Font.AllUppercase
                        verticalAlignment: Text.AlignBottom
                    }
                    RowLayout {
                        visible: modelData.kind === "item"
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        Text {
                            text: modelData.title || ""
                            color: modelData.matchIndex === commands.highlight ? Theme.background : Theme.text
                            font.family: Theme.fontUi
                            font.pixelSize: 13
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        Text {
                            visible: modelData.kind === "item" && !!modelData.shortcut
                            text: modelData.shortcut || ""
                            color: modelData.matchIndex === commands.highlight ? Theme.background : Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: modelData.kind === "item"
                        hoverEnabled: true
                        onEntered: commands.highlight = modelData.matchIndex
                        onClicked: commands.execute(modelData.id)
                    }
                }
            }
        }
    }

    Connections {
        target: commands
        function onPaletteOpenChanged() {
            if (commands.paletteOpen)
                search.forceActiveFocus()
        }
    }
}
