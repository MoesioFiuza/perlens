import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    anchors.fill: parent
    Rectangle { anchors.fill: parent; color: Theme.background; opacity: 0.96 }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space8

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: I18n.compareAb
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: Theme.subtitle
                font.capitalization: Font.AllUppercase
                Layout.fillWidth: true
            }
            GeometricButton { text: I18n.close; compact: true; onActivated: session.setOverlay("") }
        }
        Text {
            text: I18n.context + "  ·  " + (session.compareResult.context || "—")
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        Text {
            text: session.compareResult.limitations || ""
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            GeometricFrame {
                Layout.fillWidth: true
                Layout.fillHeight: true
                cut: 18
                ColumnLayout {
                    width: parent.width
                    Text { text: "A"; color: Theme.accent; font.family: Theme.fontDisplay; font.pixelSize: 28 }
                    Repeater {
                        model: session.compareResult.rows || []
                        Text {
                            text: modelData.metric + "  " + Number(modelData.aMean).toFixed(2)
                            color: Theme.text
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
            Item {
                Layout.preferredWidth: 48
                Layout.fillHeight: true
                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 1; height: parent.height; color: Theme.structure }
            }
            GeometricFrame {
                Layout.fillWidth: true
                Layout.fillHeight: true
                cut: 18
                ColumnLayout {
                    width: parent.width
                    Text { text: "B"; color: Theme.contrast; font.family: Theme.fontDisplay; font.pixelSize: 28 }
                    Repeater {
                        model: session.compareResult.rows || []
                        Text {
                            text: modelData.metric + "  " + Number(modelData.bMean).toFixed(2)
                                  + (modelData.relValid ? "  Δ " + Number(modelData.abs).toFixed(2) : "")
                            color: Theme.text
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
        Text {
            text: I18n.envDiffs + ": " + ((session.compareResult.diffs || []).join(" · ") || I18n.noneIdentified)
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            font.family: Theme.fontMono
            font.pixelSize: 11
        }
        RowLayout {
            GeometricButton { text: I18n.relative; compact: true; onActivated: session.compare(root.a, root.b, "relative") }
            GeometricButton { text: I18n.normalized; compact: true; onActivated: session.compare(root.a, root.b, "normalized") }
        }
    }
    property string a: ""
    property string b: ""
}
