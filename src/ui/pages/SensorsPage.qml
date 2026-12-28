import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "08"
    title: I18n.sensors

    PanelBody {
        anchors.fill: parent

        Repeater {
            model: Format.groupSensors(telemetry.sensors)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.space8
                Text {
                    text: modelData.id
                    color: Theme.text
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                    font.letterSpacing: 1.2
                    font.capitalization: Font.AllUppercase
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.space8
                    Repeater {
                        model: modelData.items
                        SensorIndicator {
                            width: 240
                            label: (modelData.label || "") + (modelData.hwmon ? " · " + modelData.hwmon : "")
                            display: modelData.display
                            unit: modelData.unit
                            available: modelData.available
                            reason: modelData.reason
                        }
                    }
                }
            }
        }

        GeometricEmptyState {
            visible: telemetry.sensors.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 88
            title: I18n.emptySensors
        }

        DiagnosticNotes { categoryFilter: "sensors" }
    }
}
