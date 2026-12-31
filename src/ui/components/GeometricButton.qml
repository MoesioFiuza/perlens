import QtQuick
import PerfLens

Item {
    id: root
    property string text: ""
    property bool checked: false
    property bool compact: false
    property color foreground: Theme.text
    property color outline: Theme.structure
    signal activated()

    implicitWidth: label.implicitWidth + Theme.space32
    implicitHeight: compact ? 32 : 40
    Accessible.role: Accessible.Button
    Accessible.name: root.text
    Accessible.onPressAction: if (root.enabled) root.activated()
    Keys.onReturnPressed: if (root.enabled) root.activated()
    Keys.onSpacePressed: if (root.enabled) root.activated()
    activeFocusOnTab: enabled

    ShapeFrame {
        anchors.fill: parent
        cut: 6
        fill: root.enabled && (root.checked || mouse.containsMouse) ? Theme.hover : Theme.surface
        stroke: !root.enabled ? Theme.structure
                : (root.activeFocus ? Theme.focus : (root.checked ? Theme.accent : root.outline))
    }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        color: root.enabled ? root.foreground : Theme.textSecondary
        font.family: Theme.fontUi
        font.pixelSize: Theme.meta
        font.letterSpacing: 1.2
        font.capitalization: Font.AllUppercase
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.enabled
        hoverEnabled: true
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.activated()
    }
}
