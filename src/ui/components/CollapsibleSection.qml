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
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        font.letterSpacing: 1.2
        Accessible.role: Accessible.Button
        Accessible.name: root.title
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
