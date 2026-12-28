import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property string indexLabel: "00"
    property string title: ""
    property string subtitle: ""
    implicitHeight: root.subtitle.length > 0 ? 48 : 36
    implicitWidth: 200

    RowLayout {
        anchors.fill: parent
        spacing: Theme.space16

        Text {
            text: root.indexLabel
            color: Theme.accent
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            font.letterSpacing: 1.4
        }

        ColumnLayout {
            spacing: 0
            Layout.fillWidth: true
            Text {
                text: root.title
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: 28
                font.weight: Font.DemiBold
                font.capitalization: Font.AllUppercase
                Layout.fillWidth: true
            }
            Text {
                visible: root.subtitle.length > 0
                text: root.subtitle
                color: Theme.textSecondary
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
            }
        }

        Item {
            Layout.fillWidth: true
        }

        Rectangle {
            width: 48
            height: 1
            color: Theme.structure
        }
        Rectangle {
            width: 8
            height: 8
            rotation: 45
            color: Theme.contrast
        }
        Rectangle {
            width: 48
            height: 1
            color: Theme.structure
        }
    }
}
