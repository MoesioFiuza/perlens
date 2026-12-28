import QtQuick
import QtQuick.Layouts
import PerfLens

ColumnLayout {
    id: root
    spacing: Theme.space8
    Layout.fillWidth: true

    readonly property var selectedTracks: {
        const out = []
        for (const track of telemetry.temporalTracks || [])
            if (track.selected)
                out.push(track)
        return out
    }

    function timeAt(x, width) {
        const t0 = Number(telemetry.temporalStartNs)
        const t1 = Number(telemetry.temporalEndNs)
        if (width <= 0 || t1 <= t0)
            return t1
        return t0 + (x / width) * (t1 - t0)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space8
        Text {
            text: I18n.temporal
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            font.letterSpacing: 1.4
            Layout.fillWidth: true
        }
        Repeater {
            model: [10, 30, 60, 300, 900]
            Text {
                text: modelData < 60 ? modelData + "s" : (modelData / 60) + "m"
                color: telemetry.temporalWindowSeconds === modelData ? Theme.accent : Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: telemetry.setTemporalWindowSeconds(modelData)
                }
            }
        }
        Text {
            text: telemetry.temporalLive ? I18n.live : I18n.inspect
            color: telemetry.temporalLive ? Theme.textSecondary : Theme.accent
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: telemetry.returnToLive()
            }
        }
    }

    Text {
        visible: telemetry.cursorExpired
        text: I18n.outOfBuffer
        color: Theme.accent
        font.family: Theme.fontUi
        font.pixelSize: Theme.meta
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }

    Text {
        text: "Motor " + Number(telemetry.engineMs).toFixed(2) + " ms"
              + (telemetry.engineDeferred ? "  ·  " + I18n.engineReduced : "")
              + "  ·  Lua " + Number(telemetry.diagnosticStats.totalMs || 0).toFixed(2) + " ms"
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: 11
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }

    Repeater {
        model: root.selectedTracks
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: modelData.label
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    Layout.fillWidth: true
                }
                Text {
                    text: {
                        const v = telemetry.cursorValues[modelData.id]
                        if (v === undefined || v === null)
                            return "—"
                        if (modelData.unit === "B/s")
                            return (v / (1024 * 1024)).toFixed(1) + " MiB/s"
                        return Number(v).toFixed(1) + (modelData.unit ? " " + modelData.unit : "")
                    }
                    color: Theme.text
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                }
            }
            SparklineItem {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                values: modelData.values || []
                timestamps: modelData.times || []
                markers: {
                    const out = []
                    for (const ev of telemetry.temporalEvents || [])
                        if (ev.metric === modelData.id)
                            out.push(ev.startNs)
                    return out
                }
                showCursor: true
                cursorTime: Number(telemetry.cursorNs)
                cursorColor: Theme.accent
                stroke: Theme[modelData.color] || Theme.seriesA
                axisColor: Theme.axis
                autoRange: modelData.unit === "B/s"
                minimum: 0
                maximum: 100
                lineWidth: 1.4
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (mouse) => telemetry.inspectAt(root.timeAt(mouse.x, width))
                }
            }
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: Theme.space8
        Repeater {
            model: telemetry.temporalTracks
            Text {
                text: modelData.label
                color: modelData.selected ? Theme.accent : Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: 11
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: telemetry.toggleTemporalMetric(modelData.id)
                }
            }
        }
    }

    Repeater {
        model: telemetry.temporalStats
        Text {
            visible: modelData.sufficient
            text: modelData.id + "  n=" + modelData.n
                  + "  μ=" + Number(modelData.mean).toFixed(1)
                  + "  P50=" + Number(modelData.median).toFixed(1)
                  + (modelData.p95Valid ? "  P95=" + Number(modelData.p95).toFixed(1) : "  P95=insuf.")
                  + (modelData.p99Valid ? "  P99=" + Number(modelData.p99).toFixed(1) : "")
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: 11
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }

    Repeater {
        model: telemetry.temporalCorrelations
        Text {
            text: modelData.valid
                  ? modelData.a + " × " + modelData.b + "  r=" + Number(modelData.pearson).toFixed(2)
                    + "  ρ=" + Number(modelData.spearman).toFixed(2)
                    + "  lag=" + modelData.lag + "  n=" + modelData.pairs
                  : modelData.a + " × " + modelData.b + "  " + (modelData.reason || "sem correlação")
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: 11
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }

    Repeater {
        model: telemetry.temporalEvents
        Text {
            text: (modelData.active ? "● " : "○ ") + modelData.type + "  " + modelData.metric
                  + "  " + Number(modelData.observed).toFixed(1)
            color: modelData.active ? Theme.accent : Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: 11
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }
}
