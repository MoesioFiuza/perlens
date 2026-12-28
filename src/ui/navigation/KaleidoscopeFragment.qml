import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import PerfLens
import "KaleidoscopeGeometry.js" as Geo

Item {
    id: tile
    required property int slot
    required property var vertices
    required property string title
    required property string value
    property string unit: ""
    property string detail: ""
    property string description: ""
    property string status: "available"
    property bool flow: false
    property bool selected: false
    property real angle: 0
    readonly property bool isCore: slot === 0
    readonly property bool emphasized: hover.hovered || activeFocus
    readonly property var localVertices: Geo.shifted(vertices, Geo.half, Geo.half)
    readonly property var caption: Geo.caption(localVertices, Geo.half, isCore)
    signal activated()
    signal directionRequested(int dx, int dy)

    width: Geo.tileBox
    height: Geo.tileBox
    activeFocusOnTab: true
    objectName: "fragment" + slot
    Accessible.role: Accessible.Button
    Accessible.name: title
    Accessible.description: [value + (unit ? " " + unit : ""), detail, description].filter(s => s).join(" · ")
    Accessible.onPressAction: tile.activated()
    Keys.onReturnPressed: activated()
    Keys.onEnterPressed: activated()
    Keys.onSpacePressed: activated()
    Keys.onLeftPressed: directionRequested(-1, 0)
    Keys.onRightPressed: directionRequested(1, 0)
    Keys.onUpPressed: directionRequested(0, -1)
    Keys.onDownPressed: directionRequested(0, 1)

    containmentMask: QtObject {
        function contains(point: point): bool {
            return face.contains(face.mapFromItem(tile, point))
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler {
        gesturePolicy: TapHandler.WithinBounds
        onTapped: {
            tile.forceActiveFocus(Qt.MouseFocusReason)
            tile.activated()
        }
    }

    ToolTip.visible: hover.hovered && (tile.description.length > 0 || detailText.truncated
                     || (valueText.visible && valueText.truncated) || (flowValue.visible && flowValue.truncated))
    ToolTip.delay: 450
    ToolTip.text: Accessible.description

    Shape {
        id: face
        anchors.fill: parent
        rotation: tile.angle
        containsMode: Shape.FillContains
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: tile.isCore ? (Theme.dark ? "#272727" : "#1C1C1C")
                                  : tile.emphasized ? Theme.hover
                                  : tile.slot % 2 === 0 ? (Theme.dark ? "#1A1A1A" : "#DAD8D2") : Theme.surface
            strokeColor: tile.selected ? Theme.accent : tile.emphasized ? Theme.focus : Theme.structure
            strokeWidth: tile.selected || tile.emphasized ? 2 : 1
            joinStyle: ShapePath.BevelJoin
            PathPolyline { path: tile.localVertices.concat([tile.localVertices[0]]) }
        }
        ShapePath {
            strokeColor: tile.isCore ? "#72706D" : "transparent"
            fillColor: "transparent"
            strokeWidth: 1
            PathPolyline {
                path: {
                    if (!tile.isCore)
                        return []
                    const inner = Geo.inset(tile.localVertices, 10)
                    return inner.concat([inner[0]])
                }
            }
        }
    }

    // Chords are measured against the stationary face, with padding for the
    // small transient rotation. The text itself is never rotated.
    Text {
        x: tile.caption[0].x
        y: tile.caption[0].y
        width: tile.caption[0].width
        height: tile.caption[0].height
        text: tile.title
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: tile.isCore ? "#F5F4F0" : Theme.textSecondary
        font.family: Theme.fontDisplay
        font.pixelSize: 23
        font.weight: Font.Bold
        font.capitalization: Font.AllUppercase
    }

    Text {
        id: valueText
        visible: !tile.flow || tile.status !== "available"
        x: tile.caption[1].x
        y: tile.caption[1].y
        width: tile.caption[1].width
        height: tile.caption[1].height
        text: tile.value + (tile.unit ? (tile.unit === "%" ? "" : " ") + tile.unit : "")
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: tile.isCore ? "#F5F4F0" : tile.status === "stale" ? Theme.warning
                                  : tile.status !== "available" ? Theme.unavailable : Theme.text
        font.family: Theme.fontMono
        font.pixelSize: tile.isCore ? 24 : 36
        font.weight: Font.DemiBold
        font.kerning: false
    }

    Item {
        x: tile.caption[1].x
        y: tile.caption[1].y
        width: tile.caption[1].width
        height: tile.caption[1].height
        visible: tile.flow && tile.status === "available"
        Row {
            anchors.centerIn: parent
            spacing: 5
            Text {
                id: flowValue
                width: Math.min(implicitWidth, Math.max(0, tile.caption[1].width - flowUnit.implicitWidth - 5))
                text: tile.value
                elide: Text.ElideRight
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 28
                font.weight: Font.DemiBold
                font.kerning: false
            }
            Text {
                id: flowUnit
                anchors.baseline: flowValue.baseline
                text: tile.unit
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: 15
            }
        }
    }

    Text {
        id: detailText
        x: tile.caption[2].x
        y: tile.caption[2].y
        width: tile.caption[2].width
        height: tile.caption[2].height
        text: tile.detail
        color: tile.isCore ? "#CCC9C2" : Theme.textSecondary
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        font.family: Theme.fontMono
        font.pixelSize: tile.flow ? 15 : 17
    }

    Rectangle {
        visible: tile.isCore
        width: 23
        height: 23
        anchors.horizontalCenter: parent.horizontalCenter
        y: tile.caption[0].y - 31
        rotation: 45
        color: Theme.accent
    }
}
