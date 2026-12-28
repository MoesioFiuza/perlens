import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property int cut: Theme.cut
    property color fill: Theme.surface
    property color stroke: Theme.structure
    property bool showDiagonals: false
    default property alias content: inner.data

    implicitWidth: 120
    implicitHeight: inner.childrenRect.height + Theme.space16 * 2

    ShapeFrame {
        anchors.fill: parent
        cut: root.cut
        fill: root.fill
        stroke: root.stroke
        showDiagonals: root.showDiagonals
    }

    Item {
        id: inner
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.space12
        height: childrenRect.height
    }
}
