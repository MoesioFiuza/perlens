import QtQuick
import QtQuick.Layouts
import PerfLens

GridLayout {
    id: root
    columns: 12
    columnSpacing: Theme.space16
    rowSpacing: Theme.space16
    property bool showGuides: false

    Repeater {
        model: root.showGuides ? 12 : 0
        Rectangle {
            parent: root
            z: -1
            width: 1
            color: Theme.grid
            height: root.height
            x: (index + 1) * (root.width / 12)
            visible: index < 11
        }
    }
}
