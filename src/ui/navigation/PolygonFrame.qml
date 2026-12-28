import QtQuick
import QtQuick.Shapes
import PerfLens

Shape {
    id: root
    property string kind: "chamfer"
    property color fill: Theme.surface
    property color stroke: Theme.structure
    property int strokePx: 1
    preferredRendererType: Shape.CurveRenderer
    containsMode: Shape.FillContains

    PolygonGeometry { id: geo }

    readonly property var pts: {
        const _k = root.kind
        const _w = Math.max(root.width, 2)
        const _h = Math.max(root.height, 2)
        return geo.vertices(_k, _w, _h)
    }

    readonly property var inset: geo.inset(root.kind)

    ShapePath {
        fillColor: root.fill
        strokeColor: root.stroke
        strokeWidth: root.strokePx
        startX: root.pts[0].x
        startY: root.pts[0].y
        PathLine { x: root.pts[1].x; y: root.pts[1].y }
        PathLine { x: root.pts[2].x; y: root.pts[2].y }
        PathLine { x: root.pts[3].x; y: root.pts[3].y }
        PathLine { x: root.pts[4].x; y: root.pts[4].y }
        PathLine { x: root.pts[5].x; y: root.pts[5].y }
        PathLine { x: root.pts[6].x; y: root.pts[6].y }
        PathLine { x: root.pts[7].x; y: root.pts[7].y }
        PathLine { x: root.pts[0].x; y: root.pts[0].y }
    }
}
