pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    id: page
    indexLabel: "08"
    title: I18n.sensors
    readonly property var groups: Format.groupSensors(telemetry.sensors)

    PanelBody {
        anchors.fill: parent

        Repeater {
            model: page.groups.length
            GeometricFrame {
                id: device
                required property int index
                readonly property var group: page.groups[index] || ({title: "", items: []})
                Layout.fillWidth: true
                Layout.maximumWidth: 1180
                Layout.alignment: Qt.AlignLeft
                ColumnLayout {
                    width: parent.width
                    spacing: Theme.space8
                    Text {
                        text: device.group.title
                        color: Theme.text
                        font.family: Theme.fontDisplay
                        font.pixelSize: Theme.subtitle
                        font.capitalization: Font.AllUppercase
                        font.weight: Font.DemiBold
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: width >= 920 ? 3 : width >= 612 ? 2 : 1
                        columnSpacing: Theme.space24
                        rowSpacing: Theme.space12
                        Repeater {
                            model: device.group.items.length
                            SensorIndicator {
                                required property int index
                                Layout.fillWidth: true
                                Layout.preferredWidth: 300
                                Layout.maximumWidth: 470
                                Layout.alignment: Qt.AlignBottom | Qt.AlignLeft
                                sensor: device.group.items[index] || ({})
                            }
                        }
                    }
                }
            }
        }

        GeometricEmptyState {
            visible: telemetry.sensors.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 88
            title: telemetry.collectionPaused ? I18n.collectionPaused
                   : telemetry.collectionState === "idle" ? I18n.waitingSample : I18n.emptySensors
        }

        DiagnosticNotes { categoryFilter: "sensors" }
    }
}
