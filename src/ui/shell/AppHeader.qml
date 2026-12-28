import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    implicitHeight: 72

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space24
        anchors.rightMargin: Theme.space24
        spacing: Theme.space16

        BrandMark {
            Layout.preferredWidth: 40
            Layout.preferredHeight: 40
        }

        Column {
            spacing: 0
            Text {
                text: I18n.appName
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: 28
                font.weight: Font.DemiBold
            }
            Text {
                text: appSubtitle
                color: Theme.textSecondary
                font.family: Theme.fontUi
                font.pixelSize: 11
                font.letterSpacing: 0.8
            }
        }

        Item { Layout.fillWidth: true }

        SessionDock {
            Layout.alignment: Qt.AlignVCenter
        }

        CommandCore {
            Layout.preferredWidth: 44
            Layout.preferredHeight: 44
            Layout.alignment: Qt.AlignVCenter
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.structure
    }
}
