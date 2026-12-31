import QtQuick
import QtQuick.Layouts
import PerfLens

ColumnLayout {
    id: root
    property string title: ""
    property bool expanded: false
    default property alias content: body.data
    spacing: Theme.space8
    Layout.fillWidth: true

    Text {
        text: (root.expanded ? "▾  " : "▸  ") + root.title
        color: activeFocus ? Theme.focus : Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        font.letterSpacing: 1.2
        Accessible.role: Accessible.Button
        Accessible.name: root.title
        Accessible.onPressAction: root.expanded = !root.expanded
        activeFocusOnTab: true
        Keys.onReturnPressed: root.expanded = !root.expanded
        Keys.onSpacePressed: root.expanded = !root.expanded
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.expanded = !root.expanded
        }
    }

    ColumnLayout {
        id: body
        visible: root.expanded
        Layout.fillWidth: true
        spacing: Theme.space8
    }
}
