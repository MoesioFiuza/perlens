import QtQuick
import PerfLens

Item {
    id: root
    property real value: 0
    property bool available: false
    property int segments: 12
    property color active: Theme.accent
    property color idle: Theme.structure
    implicitWidth: 120
    implicitHeight: 16

    Row {
        anchors.fill: parent
        spacing: 3
        Repeater {
            model: root.segments
            Rectangle {
                width: Math.max(2, (root.width - (root.segments - 1) * 3) / root.segments)
                height: root.height
                color: root.available && (index / root.segments) < (root.value / 100) ? root.active : root.idle
            }
        }
    }
}
