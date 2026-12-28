import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property string label: ""
    property string display: "—"
    property string unit: ""
    property bool available: false
    property string reason: ""
    implicitWidth: 160
    implicitHeight: 56

    ShapeFrame {
        anchors.fill: parent
        cut: 8
        fill: Theme.surface
        stroke: Theme.structure
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space8
        spacing: 4
        Text {
            text: root.label
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            font.capitalization: Font.AllUppercase
        }
        Row {
            spacing: 6
            Text {
                text: root.available ? root.display : "—"
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 18
            }
            Text {
                text: root.unit
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
            }
        }
        Text {
            visible: !root.available
            text: root.reason.length ? root.reason : "Indisponível"
            color: Theme.unavailable
            font.family: Theme.fontUi
            font.pixelSize: 11
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }
}
