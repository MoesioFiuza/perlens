import QtQuick
import QtQuick.Shapes
import PerfLens

Item {
    id: root
    implicitWidth: 40
    implicitHeight: 40
    Accessible.ignored: true

    property color coal: Theme.contrast
    property color concrete: Theme.surface
    property color accent: Theme.accent

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: root.coal
            strokeWidth: 1.2
            startX: 1; startY: 1
            PathLine { x: width - 1; y: 1 }
            PathLine { x: width - 1; y: height - 1 }
            PathLine { x: 1; y: height - 1 }
            PathLine { x: 1; y: 1 }
        }
        ShapePath {
            fillColor: root.coal
            strokeColor: "transparent"
            startX: 4; startY: 4
            PathLine { x: width * 0.46; y: 4 }
            PathLine { x: width * 0.46; y: 10 }
            PathLine { x: 10; y: 10 }
            PathLine { x: 10; y: height * 0.46 }
            PathLine { x: 4; y: height * 0.46 }
            PathLine { x: 4; y: 4 }
        }
        ShapePath {
            fillColor: root.concrete
            strokeColor: root.coal
            strokeWidth: 1
            startX: width * 0.54; startY: 4
            PathLine { x: width - 4; y: 4 }
            PathLine { x: width - 4; y: height * 0.46 }
            PathLine { x: width - 10; y: height * 0.46 }
            PathLine { x: width - 10; y: 10 }
            PathLine { x: width * 0.54; y: 10 }
            PathLine { x: width * 0.54; y: 4 }
        }
        ShapePath {
            fillColor: root.concrete
            strokeColor: root.coal
            strokeWidth: 1
            startX: 4; startY: height * 0.54
            PathLine { x: 10; y: height * 0.54 }
            PathLine { x: 10; y: height - 10 }
            PathLine { x: width * 0.46; y: height - 10 }
            PathLine { x: width * 0.46; y: height - 4 }
            PathLine { x: 4; y: height - 4 }
            PathLine { x: 4; y: height * 0.54 }
        }
        ShapePath {
            fillColor: root.coal
            strokeColor: "transparent"
            startX: width - 4; startY: height * 0.54
            PathLine { x: width - 4; y: height - 4 }
            PathLine { x: width * 0.54; y: height - 4 }
            PathLine { x: width * 0.54; y: height - 10 }
            PathLine { x: width - 10; y: height - 10 }
            PathLine { x: width - 10; y: height * 0.54 }
            PathLine { x: width - 4; y: height * 0.54 }
        }
        ShapePath {
            fillColor: root.accent
            strokeColor: "transparent"
            startX: width / 2; startY: height * 0.34
            PathLine { x: width * 0.66; y: height / 2 }
            PathLine { x: width / 2; y: height * 0.66 }
            PathLine { x: width * 0.34; y: height / 2 }
            PathLine { x: width / 2; y: height * 0.34 }
        }
    }
}
