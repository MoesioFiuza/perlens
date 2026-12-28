import QtQuick
import PerfLens

Item {
    id: root
    property string indexLabel: "00"
    property string title: ""
    property bool selected: false
    signal activated()

    implicitWidth: Math.max(72, titleLabel.implicitWidth + Theme.space16)
    implicitHeight: 52
    Accessible.role: Accessible.PageTab
    Accessible.name: root.indexLabel + " " + root.title
    Accessible.checkable: true
    Accessible.checked: root.selected
    Accessible.onPressAction: root.activated()
    Keys.onReturnPressed: root.activated()
    Keys.onSpacePressed: root.activated()
    activeFocusOnTab: true

    Column {
        anchors.centerIn: parent
        spacing: 2
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.indexLabel
            color: root.selected ? Theme.accent : Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
        Text {
            id: titleLabel
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.title
            color: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: 11
            font.letterSpacing: 0.8
            font.capitalization: Font.AllUppercase
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        width: root.selected ? parent.width - 8 : 8
        height: 2
        color: root.selected ? Theme.accent : (root.activeFocus ? Theme.contrast : "transparent")
        Behavior on width { NumberAnimation { duration: Theme.motionFast } }
    }

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.color: root.activeFocus ? Theme.focus : "transparent"
        border.width: 1
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.activated()
    }
}
