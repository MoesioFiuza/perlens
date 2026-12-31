import QtQuick
import QtQuick.Layouts
import PerfLens

ColumnLayout {
    id: root
    spacing: Theme.space8
    Layout.fillWidth: true

    readonly property var groups: {
        const map = {}
        const order = []
        const list = (telemetry.diagnostics || []).slice()
        if (typeof luaStudio !== "undefined" && luaStudio.integrateDiagnostics) {
            const extra = luaStudio.customDiagnostics || []
            for (let i = 0; i < extra.length; ++i) {
                list.push({
                    category: "personalizado",
                    title: extra[i].title,
                    observation: extra[i].observation,
                    hypothesis: extra[i].hypothesis,
                    limitations: extra[i].limitations,
                    entity: extra[i].entity,
                    origin: "custom",
                    active: true,
                    evidence: extra[i].evidence
                })
            }
        }
        for (let i = 0; i < list.length; ++i) {
            const d = list[i]
            const key = d.category || "outros"
            if (!map[key]) {
                map[key] = []
                order.push(key)
            }
            map[key].push(d)
        }
        const rows = []
        for (let i = 0; i < order.length; ++i)
            rows.push({ category: order[i], items: map[order[i]] })
        return rows
    }

    readonly property int activeCount: {
        let n = 0
        const list = telemetry.diagnostics || []
        for (let i = 0; i < list.length; ++i)
            if (list[i].active)
                ++n
        return n
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space8
        Text {
            text: I18n.diagnostics
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            font.letterSpacing: 1.4
            Layout.fillWidth: true
        }
        Text {
            text: telemetry.ruleCount + " " + I18n.rules + "  ·  " + root.activeCount + " " + I18n.actives
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }
    }

    Text {
        visible: telemetry.diagnosticStats.deferred || telemetry.diagnosticStats.failed > 0
        text: telemetry.diagnosticStats.failed > 0 ? qsTr("Falha em %n regra(s)", "", telemetry.diagnosticStats.failed)
                                                    : qsTr("Análise reduzida")
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: 11
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }

    Text {
        visible: root.groups.length === 0
        text: I18n.noObservation
        color: Theme.textSecondary
        font.family: Theme.fontUi
        font.pixelSize: Theme.meta
        Layout.fillWidth: true
    }

    Repeater {
        model: root.groups
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                text: String(modelData.category).toUpperCase()
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                font.letterSpacing: 1.2
            }
            Repeater {
                model: modelData.items
                GeometricFrame {
                    Layout.fillWidth: true
                    ColumnLayout {
                        width: parent.width
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: modelData.title
                                color: Theme.text
                                font.family: Theme.fontDisplay
                                font.pixelSize: Theme.body
                                font.capitalization: Font.AllUppercase
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                text: modelData.life === "active" ? I18n.active
                                      : (modelData.life === "inconclusive" ? qsTr("Inconclusivo") : I18n.closed)
                                color: modelData.life === "active" ? Theme.text : Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                            }
                        }
                        Text {
                            text: modelData.observation
                            color: Theme.text
                            font.family: Theme.fontUi
                            font.pixelSize: 13
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        Text {
                            text: I18n.hypothesis + "  ·  " + modelData.hypothesis
                            color: Theme.textSecondary
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.meta
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: modelData.limitations && modelData.limitations.length
                            text: I18n.limitation + "  ·  " + modelData.limitations
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        CollapsibleSection {
                            title: I18n.evidence
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                Repeater {
                                    model: modelData.evidence || []
                                    Text {
                                        text: modelData
                                        color: Theme.accent
                                        font.family: Theme.fontMono
                                        font.pixelSize: 11
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: telemetry.inspectEvidence([modelData], 0, 60)
                                        }
                                    }
                                }
                            }
                        }
                        Text {
                            text: I18n.window + " " + modelData.windowSeconds + " s  ·  " + modelData.entity
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    telemetry.inspectDiagnostic(modelData.ruleId, modelData.startNs, modelData.windowSeconds)
                                    telemetry.inspectEvidence(modelData.evidence || [], modelData.startNs, modelData.windowSeconds)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
