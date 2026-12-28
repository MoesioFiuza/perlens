import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property string title: "Sem dados"
    property string detail: ""
    implicitHeight: 88
    implicitWidth: 240

    ShapeFrame {
        anchors.fill: parent
        cut: 12
        fill: "transparent"
        stroke: Theme.structure
        showDiagonals: false
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width - Theme.space32
        spacing: Theme.space8
        Text {
            text: root.title
            color: Theme.text
            font.family: Theme.fontDisplay
            font.pixelSize: Theme.subtitle
            font.capitalization: Font.AllUppercase
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
        Text {
            visible: root.detail.length > 0
            text: root.detail
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
    }
}
