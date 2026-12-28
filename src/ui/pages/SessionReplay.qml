import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

Item {
    anchors.fill: parent
    Rectangle { anchors.fill: parent; color: Theme.background; opacity: 0.96 }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space24
        spacing: Theme.space8

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: I18n.replay + "  ·  " + session.replayId
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: Theme.subtitle
                font.capitalization: Font.AllUppercase
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            GeometricButton { text: I18n.close; compact: true; onActivated: session.closeReplay() }
        }
        Text {
            text: I18n.replayLuaHeld
            color: Theme.accent
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
        RowLayout {
            GeometricButton { text: session.replayPlaying ? I18n.pauseRec : I18n.play; compact: true; onActivated: session.setReplayPlaying(!session.replayPlaying) }
            Repeater {
                model: [0.5, 1, 2, 4]
                Text {
                    text: modelData + "×"
                    color: session.replaySpeed === modelData ? Theme.accent : Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                    MouseArea {
                        anchors.fill: parent
                        onClicked: session.setReplaySpeed(modelData)
                    }
                }
            }
            Text {
                text: Format.duration(session.replayCursor / 1e9) + " / " + Format.duration(session.replayDuration / 1e9)
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.space8
            rowSpacing: Theme.space8
            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: 120
                compact: true
                title: "CPU"
                values: (session.replaySeries["cpu.utilization"] && session.replaySeries["cpu.utilization"].values) || []
                times: (session.replaySeries["cpu.utilization"] && session.replaySeries["cpu.utilization"].times) || []
                available: true
            }
            TelemetryChart {
                Layout.fillWidth: true
                Layout.preferredHeight: 120
                compact: true
                title: "GPU"
                values: (session.replaySeries["gpu.utilization"] && session.replaySeries["gpu.utilization"].values) || []
                times: (session.replaySeries["gpu.utilization"] && session.replaySeries["gpu.utilization"].times) || []
                available: true
            }
        }
        Text {
            text: "Marcadores"
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
        Repeater {
            model: session.replayMarkers
            Text {
                text: modelData.title + "  ·  " + Format.duration(modelData.relNs / 1e9)
                color: Theme.text
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
                MouseArea { anchors.fill: parent; onClicked: session.setReplayCursor(modelData.relNs) }
            }
        }
        Repeater {
            model: session.replayDiagnostics
            Text {
                text: modelData.life + "  ·  " + modelData.title + " — " + modelData.observation
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
            }
        }
    }
}
