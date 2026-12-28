import QtQuick
import QtQuick.Shapes
import PerfLens

Item {
    id: root
    property real value: 0
    property bool available: false
    property int ticks: 16
    implicitWidth: 96
    implicitHeight: 96

    Repeater {
        model: root.ticks
        Rectangle {
            width: 2
            height: root.available && (index / root.ticks) <= (root.value / 100) ? 14 : 8
            color: root.available && (index / root.ticks) <= (root.value / 100) ? Theme.accent : Theme.structure
            x: root.width / 2 - 1
            y: 4
            transformOrigin: Item.Bottom
            rotation: (360 / root.ticks) * index
            transform: Translate { y: root.height / 2 - 4 }
        }
    }

    Rectangle {
        width: 8
        height: 8
        rotation: 45
        color: Theme.contrast
        anchors.centerIn: parent
    }
}
