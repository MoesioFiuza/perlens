import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property string label: ""
    property var metric: ({ display: "—", unit: "", available: false, reason: "", status: "unavailable" })
    property string secondary: ""
    property int valueSize: 28
    implicitHeight: display.implicitHeight + Theme.space16
    implicitWidth: 160
    Layout.fillWidth: true

    ShapeFrame {
        anchors.fill: parent
        cut: 6
        fill: Theme.surface
        stroke: Theme.structure
    }

    MetricDisplay {
        id: display
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.space8
        label: root.label
        metric: root.metric
        secondary: root.secondary
        valueSize: root.valueSize
        align: Text.AlignLeft
    }
}
