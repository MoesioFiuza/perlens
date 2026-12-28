import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

Item {
    id: root
    anchors.fill: parent

    Rectangle {
        anchors.fill: parent
        color: Theme.background
        opacity: 0.96
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space24
        spacing: Theme.space8

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: I18n.sessionLibrary
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: Theme.subtitle
                font.capitalization: Font.AllUppercase
                Layout.fillWidth: true
            }
            GeometricButton {
                text: I18n.close
                compact: true
                onActivated: session.setOverlay("")
            }
        }
        Text {
            text: session.demonstration ? I18n.originDemo : I18n.originLive
            color: Theme.accent
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
        ShapeFrame {
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            cut: 6
            TextInput {
                id: search
                anchors.fill: parent
                anchors.margins: 8
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 13
                Accessible.name: "Pesquisar sessões"
            }
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: {
                const q = search.text.toLowerCase()
                const out = []
                const list = session.library || []
                for (let i = 0; i < list.length; ++i) {
                    const s = list[i]
                    if (q.length && String(s.name).toLowerCase().indexOf(q) < 0 && String(s.hardware).toLowerCase().indexOf(q) < 0)
                        continue
                    out.push(s)
                }
                return out
            }
            delegate: GeometricFrame {
                width: ListView.view.width
                ColumnLayout {
                    width: parent.width
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: modelData.name
                            color: Theme.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: Theme.body
                            font.capitalization: Font.AllUppercase
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                        }
                        Text {
                            text: modelData.origin + " · " + modelData.state
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.meta
                        }
                    }
                    Text {
                        text: modelData.hardware + "  ·  " + Format.duration(modelData.durationNs / 1e9)
                              + "  ·  " + Format.bytes(modelData.bytes)
                              + "  ·  cob " + Number(modelData.coverage).toFixed(2)
                              + "  ·  ev " + modelData.events + "  ·  diag " + modelData.diagnostics
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        GeometricButton { text: I18n.play; compact: true; onActivated: session.openReplay(modelData.id) }
                        GeometricButton {
                            text: qsTr("Frame Trace"); compact: true
                            onActivated: {
                                frameTrace.setSource(modelData.id)
                                session.setOverlay("frames")
                            }
                        }
                        GeometricButton { text: "A"; compact: true; onActivated: root.compareA = modelData.id }
                        GeometricButton { text: "B"; compact: true; onActivated: root.compareB = modelData.id }
                        GeometricButton {
                            text: I18n.compare
                            compact: true
                            enabled: root.compareA.length && root.compareB.length
                            onActivated: session.compare(root.compareA, root.compareB, "relative")
                        }
                        GeometricButton {
                            text: I18n.remove
                            compact: true
                            onActivated: session.deleteSession(modelData.id, true)
                        }
                    }
                }
            }
        }
        Text {
            visible: session.lastError && session.lastError.length
            text: session.lastError
            color: Theme.accent
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            font.family: Theme.fontMono
            font.pixelSize: 11
        }
    }
    property string compareA: ""
    property string compareB: ""
}
