import QtQuick
import QtQuick.Shapes
import PerfLens

Shape {
    id: root
    property int cut: Theme.cut
    property color fill: "transparent"
    property color stroke: Theme.structure
    property bool showDiagonals: false
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        fillColor: root.fill
        strokeColor: root.stroke
        strokeWidth: Theme.structureWidth
        startX: root.cut
        startY: 0
        PathLine { x: root.width; y: 0 }
        PathLine { x: root.width; y: root.height - root.cut }
        PathLine { x: root.width - root.cut; y: root.height }
        PathLine { x: 0; y: root.height }
        PathLine { x: 0; y: root.cut }
        PathLine { x: root.cut; y: 0 }
    }

    ShapePath {
        fillColor: "transparent"
        strokeColor: root.showDiagonals ? root.stroke : "transparent"
        strokeWidth: 1
        strokeStyle: ShapePath.DashLine
        dashPattern: [1, 3]
        startX: 0
        startY: 0
        PathLine { x: root.width; y: root.height }
    }
    ShapePath {
        fillColor: "transparent"
        strokeColor: root.showDiagonals ? root.stroke : "transparent"
        strokeWidth: 1
        strokeStyle: ShapePath.DashLine
        dashPattern: [1, 3]
        startX: root.width
        startY: 0
        PathLine { x: 0; y: root.height }
    }
}
