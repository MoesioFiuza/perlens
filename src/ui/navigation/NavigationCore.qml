import QtQuick
import PerfLens

Item {
    id: root
    property string kind: "octagon"
    property real tileRotation: 0
    property bool selected: false
    property bool highlighted: false
    property bool compact: false
    property real nudgeX: 0
    property real nudgeY: 0
    signal activated()
    signal hoverChanged(int slot, bool hovering)

    property bool hovering: false

    Accessible.role: Accessible.Button
    Accessible.name: "Visão geral"
    Accessible.onPressAction: root.activated()
    Keys.onReturnPressed: root.activated()
    Keys.onSpacePressed: root.activated()
    activeFocusOnTab: true

    transform: [
        Translate {
            x: root.nudgeX
            y: root.nudgeY + (root.hovering ? -3 : 0)
            Behavior on y { NumberAnimation { duration: Theme.motionHover; easing.type: Easing.OutCubic } }
        },
        Rotation {
            origin.x: root.width / 2
            origin.y: root.height / 2
            angle: root.tileRotation
        }
    ]

    PolygonFrame {
        id: body
        anchors.fill: parent
        kind: root.kind
        fill: root.hovering || root.highlighted ? Theme.hover : Theme.surface
        stroke: root.selected ? Theme.accent
                              : (root.activeFocus || root.highlighted ? Theme.focus : Theme.contrast)
        strokePx: root.selected ? 2 : 1
    }

    Item {
        id: caption
        x: Math.round(root.width * body.inset.l)
        y: Math.round(root.height * body.inset.t)
        width: Math.max(24, root.width * (1 - body.inset.l - body.inset.r))
        height: Math.max(24, root.height * (1 - body.inset.t - body.inset.b))
        clip: true
        rotation: -root.tileRotation

        Column {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: root.compact ? 2 : 4

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: telemetry.demonstration ? "DEMO" : "COLETA"
                color: Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: 11
                font.letterSpacing: 1.6
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: caption.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.compact ? "01  " + I18n.overview : I18n.overview
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: root.compact ? 16 : 22
                font.weight: Font.DemiBold
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: caption.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: telemetry.collectionState
                color: Theme.textSecondary
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
            }
            Text {
                visible: !root.compact && telemetry.hostname.length > 0
                anchors.horizontalCenter: parent.horizontalCenter
                width: caption.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                text: telemetry.hostname
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: 10
            }
        }
    }

    MouseArea {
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
            root.hoverChanged(0, root.hovering)
        }
    }
}
