import QtQuick
import QtQuick.Shapes
import PerfLens

Item {
    id: root
    property real value: 0
    property bool available: false
    implicitWidth: 120
    implicitHeight: 120

    Repeater {
        model: 4
        Rectangle {
            anchors.centerIn: parent
            width: root.width - index * (root.width / 5)
            height: width
            rotation: 45
            color: "transparent"
            border.width: 1
            border.color: index === 0 && root.available ? Theme.accent : Theme.structure
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.max(8, root.width * 0.22 * (root.available ? (0.3 + 0.7 * root.value / 100) : 0.3))
        height: width
        rotation: 45
        color: root.available ? Theme.accent : Theme.structure
    }
}
