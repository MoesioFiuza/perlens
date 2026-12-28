import QtQuick
import QtQuick.Shapes
import PerfLens

Item {
    id: root
    property real value: 0
    property bool available: false
    implicitWidth: 88
    implicitHeight: 88

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.structure
            strokeWidth: 1
            startX: width / 2; startY: 2
            PathLine { x: width - 2; y: height / 2 }
            PathLine { x: width / 2; y: height - 2 }
            PathLine { x: 2; y: height / 2 }
            PathLine { x: root.width / 2; y: 2 }
        }
        ShapePath {
            fillColor: root.available ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.18) : "transparent"
            strokeColor: root.available ? Theme.accent : Theme.structure
            strokeWidth: 1.5
            startX: width / 2
            startY: height / 2 - (height / 2 - 6) * (root.available ? root.value / 100 : 0.12)
            PathLine {
                x: width / 2 + (width / 2 - 6) * (root.available ? root.value / 100 : 0.12)
                y: height / 2
            }
            PathLine {
                x: width / 2
                y: height / 2 + (height / 2 - 6) * (root.available ? root.value / 100 : 0.12)
            }
            PathLine {
                x: width / 2 - (width / 2 - 6) * (root.available ? root.value / 100 : 0.12)
                y: height / 2
            }
            PathLine {
                x: root.width / 2
                y: root.height / 2 - (root.height / 2 - 6) * (root.available ? root.value / 100 : 0.12)
            }
        }
    }
}
