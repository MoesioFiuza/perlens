import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property int current: 0
    property var items: []
    signal selected(int index)
    implicitHeight: 64

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: row.implicitWidth
        contentHeight: height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick

        Row {
            id: row
            height: parent.height
            spacing: Theme.space8
            x: Math.max(0, (flick.width - implicitWidth) / 2)

            Repeater {
                model: root.items
                GeometricNavigationItem {
                    indexLabel: modelData.indexLabel
                    title: modelData.title
                    selected: root.current === index
                    onActivated: root.selected(index)
                }
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.structure
    }
}
