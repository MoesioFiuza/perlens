import QtQuick
import PerfLens

Item {
    id: root
    implicitHeight: 48
    implicitWidth: 48

    Repeater {
        model: 4
        Rectangle {
            width: 10
            height: 10
            rotation: 45
            color: Theme.structure
            anchors.centerIn: parent
            transform: Translate {
                x: [ -12, 12, -12, 12 ][index]
                y: [ -12, -12, 12, 12 ][index]
            }
        }
    }
}
