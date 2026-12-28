import QtQuick
import PerfLens

Item {
    id: root
    property int count: 8
    property int columns: 8
    property var values: []
    property bool available: false
    implicitHeight: Math.max(48, Math.ceil(Math.max(count, 1) / Math.max(columns, 1)) * 52)

    Grid {
        id: grid
        anchors.fill: parent
        columns: root.columns
        rowSpacing: 4
        columnSpacing: 4
        Repeater {
            model: root.count
            Rectangle {
                width: Math.max(8, (grid.width - (root.columns - 1) * 4) / root.columns)
                height: Math.max(8, (grid.height - (Math.ceil(root.count / root.columns) - 1) * 4) / Math.ceil(root.count / root.columns))
                color: {
                    if (!root.available)
                        return Theme.structure
                    const v = (root.values && root.values[index] !== undefined) ? root.values[index] : 0
                    if (v > 75)
                        return Theme.accent
                    if (v > 35)
                        return Theme.contrast
                    return Theme.grid
                }
            }
        }
    }
}
