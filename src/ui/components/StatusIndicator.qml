import QtQuick
import PerfLens

Item {
    id: root
    property string status: "unavailable"
    property string label: ""
    implicitWidth: Math.max(120, row.implicitWidth)
    implicitHeight: 20

    Row {
        id: row
        spacing: Theme.space8
        anchors.verticalCenter: parent.verticalCenter

        Rectangle {
            width: 8
            height: 8
            rotation: 45
            anchors.verticalCenter: parent.verticalCenter
            color: root.status === "available" || root.status === "demo" ? Theme.accent
                 : root.status === "error" ? Theme.error
                 : root.status === "stale" ? Theme.warning
                 : Theme.structure
        }
        Text {
            text: (root.label || root.status).toUpperCase()
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            font.letterSpacing: 1.2
        }
    }
}
