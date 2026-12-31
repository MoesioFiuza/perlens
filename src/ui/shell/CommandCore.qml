import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import PerfLens

Item {
    id: root
    width: origin.width
    height: origin.height
    Accessible.role: Accessible.Button
    Accessible.name: I18n.commandCore
    Accessible.onPressAction: commands.coreOpen = !commands.coreOpen

    readonly property real margin: Theme.space16
    readonly property real minCell: 140

    function overlayItem() {
        return Overlay.overlay
    }

    function placeSheet() {
        const ov = overlayItem()
        if (!ov || !sheet.opened)
            return
        const originOv = origin.mapToItem(ov, 0, 0)
        const maxW = Math.max(root.minCell + Theme.space32, ov.width - root.margin * 2)
        const maxH = Math.max(120, ov.height - root.margin * 2)
        const preferredW = Math.min(300, maxW)
        const below = ov.height - (originOv.y + origin.height) - root.margin
        const preferredH = Math.min(contentCol.implicitHeight + Theme.space16, maxH)
        const nextH = Math.min(Math.max(preferredH, 120), maxH, Math.max(below, maxH * 0.7))
        if (Math.abs(sheet.sheetW - preferredW) > 0.5)
            sheet.sheetW = preferredW
        if (Math.abs(sheet.sheetH - nextH) > 0.5)
            sheet.sheetH = nextH

        let px = originOv.x + origin.width - sheet.sheetW
        let py = originOv.y + origin.height + 6
        px = Math.max(root.margin, Math.min(px, ov.width - sheet.sheetW - root.margin))
        py = Math.max(root.margin, Math.min(py, ov.height - sheet.sheetH - root.margin))
        if (Math.abs(sheet.x - px) > 0.5)
            sheet.x = px
        if (Math.abs(sheet.y - py) > 0.5)
            sheet.y = py
    }

    component ActionChip: Item {
        id: chip
        property string label: ""
        property string commandId: ""
        property int cut: 8
        implicitHeight: 36
        Layout.fillWidth: true
        activeFocusOnTab: true
        Keys.onReturnPressed: commands.execute(chip.commandId)
        Keys.onSpacePressed: commands.execute(chip.commandId)
        ShapeFrame {
            anchors.fill: parent
            cut: chip.cut
            fill: chip.activeFocus || chipHover.containsMouse ? Theme.hover : Theme.surface
            stroke: chip.activeFocus ? Theme.accent : Theme.structure
        }
        Text {
            anchors.fill: parent
            anchors.margins: Theme.space8
            text: chip.label
            color: Theme.text
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.family: Theme.fontDisplay
            font.pixelSize: 14
            font.capitalization: Font.AllUppercase
        }
        MouseArea {
            id: chipHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: commands.execute(chip.commandId)
        }
    }

    component ToggleRow: Item {
        id: tog
        property string label: ""
        property string commandId: ""
        property bool on: false
        implicitHeight: 28
        Layout.fillWidth: true
        activeFocusOnTab: true
        Keys.onReturnPressed: commands.execute(tog.commandId)
        Keys.onSpacePressed: commands.execute(tog.commandId)
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space8
            Item {
                width: 12
                height: 12
                anchors.verticalCenter: parent.verticalCenter
                Rectangle {
                    anchors.centerIn: parent
                    width: tog.on ? 10 : 8
                    height: tog.on ? 10 : 8
                    rotation: 45
                    color: tog.on ? Theme.accent : "transparent"
                    border.color: tog.on ? Theme.accent : Theme.structure
                    border.width: 1
                }
            }
            Text {
                text: tog.label
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 11
                font.letterSpacing: 0.8
            }
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: commands.execute(tog.commandId)
        }
        Rectangle {
            visible: tog.activeFocus
            anchors.fill: parent
            color: "transparent"
            border.color: Theme.accent
            border.width: 1
        }
    }

    Item {
        id: origin
        width: 44
        height: 44
        focus: true
        activeFocusOnTab: true
        Keys.onReturnPressed: commands.coreOpen = !commands.coreOpen
        Keys.onSpacePressed: commands.coreOpen = !commands.coreOpen
        Keys.onEscapePressed: commands.coreOpen = false

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                fillColor: commands.coreOpen || originHover.containsMouse ? Theme.hover : Theme.surface
                strokeColor: commands.coreOpen || origin.activeFocus ? Theme.accent : Theme.structure
                strokeWidth: 1
                startX: 13; startY: 1
                PathLine { x: 31; y: 1 }
                PathLine { x: 43; y: 13 }
                PathLine { x: 43; y: 31 }
                PathLine { x: 31; y: 43 }
                PathLine { x: 13; y: 43 }
                PathLine { x: 1; y: 31 }
                PathLine { x: 1; y: 13 }
                PathLine { x: 13; y: 1 }
            }
        }
        Rectangle {
            width: 10
            height: 10
            rotation: 45
            anchors.centerIn: parent
            color: Theme.accent
        }
        MouseArea {
            id: originHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: commands.coreOpen = !commands.coreOpen
        }
    }

    Popup {
        id: sheet
        parent: Overlay.overlay
        modal: true
        dim: false
        padding: 0
        clip: true
        property real sheetW: 300
        property real sheetH: 280
        width: sheetW
        height: sheetH
        implicitWidth: sheetW
        implicitHeight: sheetH
        transformOrigin: Item.TopRight
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Overlay.modal: Rectangle { color: "transparent" }

        background: ShapeFrame {
            cut: 10
            fill: Theme.background
            stroke: Theme.structure
        }

        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionFast }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.motionFast; easing.type: Easing.OutCubic }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.motionFast }
            NumberAnimation { property: "scale"; from: 1; to: 0.96; duration: Theme.motionFast; easing.type: Easing.OutCubic }
        }

        onOpened: {
            placeSheet()
            Qt.callLater(placeSheet)
            contentFlick.forceActiveFocus()
        }
        onClosed: {
            if (commands.coreOpen)
                commands.coreOpen = false
            origin.forceActiveFocus()
        }

        Flickable {
            id: contentFlick
            anchors.fill: parent
            anchors.margins: Theme.space12
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: contentCol.implicitHeight
            flickableDirection: Flickable.VerticalFlick
            Keys.onEscapePressed: sheet.close()

            Column {
                id: contentCol
                width: contentFlick.width
                spacing: Theme.space8

                Text {
                    text: I18n.commandCore
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                    font.letterSpacing: 1.4
                    font.capitalization: Font.AllUppercase
                }

                Text {
                    text: I18n.sessions
                    color: Theme.accent
                    font.family: Theme.fontMono
                    font.pixelSize: 10
                    font.letterSpacing: 1.2
                    font.capitalization: Font.AllUppercase
                }
                RowLayout {
                    width: contentCol.width
                    spacing: Theme.space8
                    ActionChip { label: I18n.historical; commandId: "session.library"; cut: 10 }
                    ActionChip { label: qsTr("Comparar sessões"); commandId: "session.compare"; cut: 6 }
                }

                Text {
                    text: I18n.tools
                    color: Theme.accent
                    font.family: Theme.fontMono
                    font.pixelSize: 10
                    font.letterSpacing: 1.2
                    font.capitalization: Font.AllUppercase
                }
                ActionChip {
                    width: contentCol.width
                    label: qsTr("Frame Trace")
                    commandId: "frames.trace"
                    cut: 4
                    implicitHeight: 40
                }
                ActionChip {
                    width: contentCol.width
                    label: qsTr("Capture Hub")
                    commandId: "frames.hub"
                    cut: 6
                    implicitHeight: 40
                }
                ActionChip {
                    width: contentCol.width
                    label: I18n.luaStudio
                    commandId: "lua.open"
                    cut: 4
                    implicitHeight: 40
                }

                Text {
                    text: I18n.control
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: 10
                    font.letterSpacing: 1.2
                    font.capitalization: Font.AllUppercase
                }
                Column {
                    width: contentCol.width
                    spacing: 2
                    ToggleRow {
                        width: parent.width
                        label: I18n.collectOn
                        commandId: "collect.pause"
                        on: !telemetry.collectionPaused
                    }
                    ToggleRow {
                        width: parent.width
                        label: I18n.background
                        commandId: "collect.background"
                        on: settings.backgroundCollection
                    }
                    ToggleRow {
                        width: parent.width
                        label: I18n.animations
                        commandId: "view.motion"
                        on: !settings.reduceMotion
                    }
                    ToggleRow {
                        width: parent.width
                        label: settings.dark ? I18n.themeDark : I18n.themeLight
                        commandId: "view.theme"
                        on: settings.dark
                    }
                }

                Rectangle {
                    width: contentCol.width
                    height: 1
                    color: Theme.structure
                }
                Item {
                    width: contentCol.width
                    height: 22
                    activeFocusOnTab: true
                    Keys.onReturnPressed: commands.execute("palette.open")
                    Keys.onSpacePressed: commands.execute("palette.open")
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: I18n.commandPalette
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        font.letterSpacing: 0.8
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.right: parent.right
                        text: I18n.paletteShortcut
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: commands.execute("palette.open")
                    }
                }
            }
        }
    }

    Connections {
        target: commands
        function onCoreOpenChanged() {
            if (commands.coreOpen)
                sheet.open()
            else if (sheet.visible)
                sheet.close()
        }
        function onMatchesChanged() {
            if (sheet.visible)
                Qt.callLater(placeSheet)
        }
    }

    Connections {
        target: Overlay.overlay
        function onWidthChanged() { placeSheet() }
        function onHeightChanged() { placeSheet() }
    }
}
