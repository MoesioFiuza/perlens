import QtQuick
import QtQuick.Shapes
import PerfLens

Shape {
    id: root
    preferredRendererType: Shape.CurveRenderer
    property real leftEdge: 8
    property real topEdge: 8
    property real rightEdge: 100
    property real bottomEdge: 100
    property real coreX: 50
    property real coreY: 50
    property real coreW: 40
    property real coreH: 40
    property real lineOpacity: 0.4
    opacity: root.lineOpacity

    ShapePath {
        fillColor: "transparent"
        strokeColor: Theme.structure
        strokeWidth: 1
        startX: root.leftEdge
        startY: root.topEdge + 10
        PathLine { x: root.leftEdge + 10; y: root.topEdge }
        PathLine { x: root.rightEdge - 10; y: root.topEdge }
        PathLine { x: root.rightEdge; y: root.topEdge + 10 }
        PathLine { x: root.rightEdge; y: root.bottomEdge - 10 }
        PathLine { x: root.rightEdge - 10; y: root.bottomEdge }
        PathLine { x: root.leftEdge + 10; y: root.bottomEdge }
        PathLine { x: root.leftEdge; y: root.bottomEdge - 10 }
        PathLine { x: root.leftEdge; y: root.topEdge + 10 }
    }

    ShapePath {
        fillColor: "transparent"
        strokeColor: Theme.grid
        strokeWidth: 1
        startX: root.coreX
        startY: root.coreY
        PathLine { x: root.coreX + root.coreW; y: root.coreY + root.coreH }
    }
    ShapePath {
        fillColor: "transparent"
        strokeColor: Theme.grid
        strokeWidth: 1
        startX: root.coreX + root.coreW
        startY: root.coreY
        PathLine { x: root.coreX; y: root.coreY + root.coreH }
    }
}
