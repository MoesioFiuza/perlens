import QtQuick
import PerfLens

Item {
    id: root
    property real ratio: 0
    property bool available: false
    property string label: ""
    implicitHeight: label.length ? 38 : 18
    implicitWidth: 200

    Column {
        anchors.fill: parent
        spacing: 4
        Text {
            visible: root.label.length > 0
            width: parent.width
            text: root.label
            color: Theme.text
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            elide: Text.ElideRight
        }
        Item {
            width: parent.width
            height: 14
            ShapeFrame {
                anchors.fill: parent
                cut: 4
                fill: Theme.background
                stroke: Theme.structure
            }
            Rectangle {
                visible: root.available
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.margins: 3
                width: Math.max(0, (parent.width - 6) * Math.min(1, Math.max(0, root.ratio)))
                color: Theme.contrast
            }
        }
    }
}
