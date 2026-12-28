import QtQuick
import PerfLens

Item {
    id: root
    property int slot: 1
    property string indexLabel: "00"
    property string title: ""
    property string primary: "—"
    property string primaryUnit: ""
    property string secondary: ""
    property bool available: false
    property string status: "unavailable"
    property string reason: ""
    property string kind: "chamfer"
    property real tileRotation: 0
    property bool selected: false
    property bool highlighted: false
    property bool compact: false
    property real nudgeX: 0
    property real nudgeY: 0
    signal activated()
    signal hoverChanged(int slot, bool hovering)

    Accessible.role: Accessible.Button
    Accessible.name: root.indexLabel + " " + root.title + " " + root.primary
    Accessible.onPressAction: root.activated()
    Keys.onReturnPressed: root.activated()
    Keys.onSpacePressed: root.activated()
    activeFocusOnTab: true

    transform: [
        Translate {
            x: root.nudgeX + (hovering ? (root.compact ? 3 : 5) : 0)
            y: root.nudgeY + (hovering ? (root.compact ? 0 : -3) : 0)
            Behavior on x { NumberAnimation { duration: Theme.motionHover; easing.type: Easing.OutCubic } }
            Behavior on y { NumberAnimation { duration: Theme.motionHover; easing.type: Easing.OutCubic } }
        },
        Rotation {
            origin.x: root.width / 2
            origin.y: root.height / 2
            angle: root.tileRotation
        }
    ]

    property bool hovering: false

    PolygonFrame {
        id: body
        anchors.fill: parent
        kind: root.kind
        fill: root.hovering || root.highlighted ? Theme.hover : Theme.surface
        stroke: root.selected ? Theme.accent
                              : (root.activeFocus || root.highlighted ? Theme.focus : Theme.structure)
        strokePx: root.selected ? 2 : 1
    }

    Item {
        id: caption
        x: Math.round(widthBase * body.inset.l)
        y: Math.round(heightBase * body.inset.t)
        width: Math.max(24, widthBase * (1 - body.inset.l - body.inset.r))
        height: Math.max(24, heightBase * (1 - body.inset.t - body.inset.b))
        readonly property real widthBase: root.width
        readonly property real heightBase: root.height
        clip: true
        rotation: -root.tileRotation

        Column {
            id: col
            width: caption.width
            anchors.verticalCenter: parent.verticalCenter
            spacing: root.compact ? 2 : 4

            Row {
                spacing: 6
                width: caption.width
                Text {
                    text: root.indexLabel
                    color: root.selected ? Theme.accent : Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                    font.letterSpacing: 0.8
                }
                Text {
                    id: titleLabel
                    text: root.title
                    color: Theme.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: root.compact ? 14 : 18
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.4
                    font.capitalization: Font.AllUppercase
                    wrapMode: Text.NoWrap
                    elide: Text.ElideNone
                    width: Math.max(20, caption.width - 36)
                }
            }

            Row {
                spacing: 6
                Text {
                    text: root.available ? root.primary : "—"
                    color: root.available ? Theme.text : Theme.unavailable
                    font.family: Theme.fontMono
                    font.pixelSize: root.compact ? 20 : 26
                    font.weight: Font.Medium
                    font.preferShaping: false
                    font.kerning: false
                }
                Text {
                    visible: root.available && root.primaryUnit.length > 0
                    text: root.primaryUnit
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: root.compact ? 11 : 13
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 3
                }
            }

            Text {
                width: caption.width
                visible: caption.height >= 64
                         && ((!root.available && root.reason.length) || (root.available && root.secondary.length))
                text: root.available ? root.secondary : root.reason
                color: root.available ? Theme.textSecondary : (root.status === "stale" ? Theme.warning : Theme.unavailable)
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: function (event) {
            if (body.contains(Qt.point(event.x, event.y)))
                root.activated()
        }
        onPositionChanged: function (event) {
            root.hovering = body.contains(Qt.point(event.x, event.y))
        }
        onContainsMouseChanged: {
            if (!containsMouse)
                root.hovering = false
            root.hoverChanged(root.slot, root.hovering)
        }
    }

    onHoveringChanged: root.hoverChanged(root.slot, hovering)
}
