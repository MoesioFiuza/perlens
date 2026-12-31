import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import PerfLens
import "../Format.js" as Format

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

    function name(id) {
        const track = (telemetry.temporalTracks || []).find(item => item.id === id)
        return Format.metricName(id, track ? track.label : "")
    }

    function reading(id, v) {
        const track = (telemetry.temporalTracks || []).find(t => t.id === id)
        const unit = track ? track.unit : ""
        return unit === "B/s" ? Format.rate(v) : Format.measure(v, unit)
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
                text: Format.duration(modelData)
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
        visible: telemetry.engineDeferred
        text: qsTr("Análise parcial")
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
                    text: root.name(modelData.id)
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    Layout.fillWidth: true
                }
                Text {
                    text: root.reading(modelData.id, telemetry.cursorValues[modelData.id])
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
                domainStart: Number(telemetry.temporalStartNs)
                domainEnd: Number(telemetry.temporalEndNs)
                gapNs: modelData.gapNs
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
                autoRange: modelData.unit !== "%"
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
                text: root.name(modelData.id)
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
            text: qsTr("%1 · %2 amostras · Cobertura %3")
                  .arg(root.name(modelData.id)).arg(Format.number(modelData.n, 0)).arg(Format.percent(modelData.coverage))
                  + (modelData.sufficient ? qsTr(" · Média %1 · P50 %2 · P95 %3 · P99 %4")
                      .arg(root.reading(modelData.id, modelData.mean)).arg(root.reading(modelData.id, modelData.median))
                      .arg(root.reading(modelData.id, modelData.p95)).arg(root.reading(modelData.id, modelData.p99))
                      : qsTr(" · Amostras insuficientes"))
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
            text: root.name(modelData.a) + " × " + root.name(modelData.b) + " · "
                  + (modelData.valid
                     ? qsTr("r %1 · ρ %2 · %3 pares · Cobertura %4")
                       .arg(Format.number(modelData.pearson, 2)).arg(Format.number(modelData.spearman, 2))
                       .arg(Format.number(modelData.pairs, 0)).arg(Format.percent(modelData.coverage))
                       + (modelData.lagSeconds ? qsTr(" · Defasagem %1").arg(Format.measure(modelData.lagSeconds, "s", 2)) : "")
                     : (modelData.pairs < 12 ? qsTr("Amostras insuficientes") : qsTr("Inconclusivo")))
            HoverHandler { id: correlationHover }
            ToolTip.visible: correlationHover.hovered
            ToolTip.text: modelData.valid ? qsTr("%1 pares/s · Alinhamento %2\n%3")
                .arg(Format.number(modelData.frequency, 2)).arg(Format.percent(modelData.alignment)).arg(modelData.limitation)
                : (modelData.pairs < 12 ? qsTr("Mínimo de 12 pares.") : modelData.reason)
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
            text: (({spike: qsTr("Pico"), drop: qsTr("Queda"), sustained_shift: qsTr("Tendência"),
                    instability: qsTr("Instabilidade"), threshold: qsTr("Limiar"), pressure: qsTr("Pressão"),
                    baseline_deviation: qsTr("Desvio"), collection_gap: qsTr("Lacuna de coleta")})[modelData.type] || qsTr("Evento"))
                  + " · " + root.name(modelData.metric) + " · "
                  + (modelData.insufficient ? qsTr("Inconclusivo") : (modelData.active ? qsTr("Ativo") : qsTr("Encerrado"))
                     + " · " + (modelData.type === "collection_gap" ? Format.measure(modelData.observed, "ms")
                                : root.reading(modelData.metric, modelData.observed)))
            color: modelData.active ? Theme.accent : Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: 11
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }
}
