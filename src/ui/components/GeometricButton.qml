import QtQuick
import PerfLens

Item {
    id: root
    property string text: ""
    property bool checked: false
    property bool compact: false
    signal activated()

    implicitWidth: label.implicitWidth + Theme.space32
    implicitHeight: compact ? 32 : 40
    Accessible.role: Accessible.Button
    Accessible.name: root.text
    Accessible.onPressAction: root.activated()
    Keys.onReturnPressed: root.activated()
    Keys.onSpacePressed: root.activated()
    activeFocusOnTab: true

    ShapeFrame {
        anchors.fill: parent
        cut: 6
        fill: root.enabled && (root.checked || mouse.containsMouse) ? Theme.hover : Theme.surface
        stroke: !root.enabled ? Theme.structure
                : (root.activeFocus ? Theme.focus : (root.checked ? Theme.accent : Theme.structure))
    }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        color: root.enabled ? Theme.text : Theme.textSecondary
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
