import QtQuick
import PerfLens

Item {
    id: root
    property bool vertical: false
    property color stroke: Theme.structure
    property bool diamond: true

    implicitWidth: vertical ? 16 : 120
    implicitHeight: vertical ? 120 : 16

    Rectangle {
        color: root.stroke
        width: root.vertical ? 1 : parent.width
        height: root.vertical ? parent.height : 1
        anchors.centerIn: parent
    }

    Rectangle {
        visible: root.diamond
        width: 8
        height: 8
        rotation: 45
        color: Theme.accent
        anchors.centerIn: parent
    }
}
