import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    implicitHeight: 48

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Theme.structure
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.space24
        anchors.rightMargin: Theme.space24
        spacing: Theme.space16

        Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: telemetry.distribution
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
        AxialDivider { implicitWidth: 16; implicitHeight: 16; diamond: false }
        Text {
            text: telemetry.session.length ? telemetry.session : I18n.unknownSession
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
        AxialDivider { implicitWidth: 16; implicitHeight: 16; diamond: false }
        Text {
            text: "v" + telemetry.appVersion
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }

        StatusIndicator {
            status: telemetry.collectionPaused ? "paused" : telemetry.collectionState
            label: telemetry.collectionPaused ? (telemetry.demonstration ? I18n.demonstration + " · " : "") + I18n.collectionPaused
                : telemetry.demonstration ? I18n.demonstration
                : telemetry.collectionState === "live" ? I18n.live
                : telemetry.collectionState === "not-implemented" ? I18n.unavailable : qsTr("Iniciando")
        }
        Text {
            text: telemetry.intervalMs + " ms"
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
    }
}
