import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

Item {
    id: root
    anchors.fill: parent
    property string a: session.compareResult.a ? session.compareResult.a.id || "" : ""
    property string b: session.compareResult.b ? session.compareResult.b.id || "" : ""
    readonly property bool frames: session.compareResult.mode === "frames"
    readonly property var result: session.compareResult

    function metricValue(value, metric) {
        if (metric.id === "coverage") return Format.percent(value)
        const count = metric.id === "presentations" || metric.id === "losses"
        const unit = ({"1/s": "FPS", "1/min": "/min", "1/J": "/J"})[metric.unit] || metric.unit
        return Format.measure(value, unit, count ? 0 : (metric.unit === "ms" ? 2 : 1))
    }
    function contextLabel(key) {
        return ({application: qsTr("Aplicação"), stream: qsTr("Stream"), resolution: qsTr("Resolução"),
                 graphics: qsTr("Qualidade gráfica"), fg: qsTr("Frame Generation"), fg_mul: qsTr("Multiplicador"),
                 driver: qsTr("Driver"), proton: qsTr("Proton"), cpu: "CPU", gpu: "GPU", duration: qsTr("Duração"),
                 coverage: qsTr("Cobertura"), losses: qsTr("Perdas"), profile: qsTr("Perfil de coleta"),
                 scenario: qsTr("Cenário"), protocol: qsTr("Protocolo"), upscaler: qsTr("Upscaler"),
                 optiscaler: "OptiScaler"})[key] || qsTr("Contexto")
    }
    function contextValue(key, value) {
        if (value === undefined || value === null || value === "") return "—"
        if (key === "duration") return Format.duration(Number(value) / 1e9)
        if (key === "coverage") return Format.percent(value)
        if (key === "losses") return Format.number(value, 0)
        return value
    }

    component ComparisonCell: Text {
        property string label
        property bool heading: false
        text: label
        Layout.fillWidth: true
        Layout.preferredWidth: 155
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        color: heading ? Theme.textSecondary : Theme.text
        wrapMode: Text.WordWrap
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space8

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: root.frames ? qsTr("Comparação de frames") : I18n.compareAb
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: Theme.subtitle
                font.capitalization: Font.AllUppercase
                Layout.fillWidth: true
            }
            GeometricButton { text: I18n.close; compact: true; onActivated: session.setOverlay("") }
        }

        Text {
            visible: session.compareBusy
            text: qsTr("Calculando")
            color: Theme.accent
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
        }

        GeometricEmptyState {
            visible: !session.compareBusy && !root.frames && !result.context
            Layout.fillWidth: true
            Layout.fillHeight: true
            title: qsTr("Selecione duas sessões")
        }
        GeometricButton {
            visible: !session.compareBusy && !root.frames && !result.context
            text: I18n.sessions
            onActivated: session.setOverlay("library")
        }
        ScrollView {
            visible: root.frames || !!result.context
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ColumnLayout {
                width: root.width - Theme.space32
                spacing: Theme.space8

                ComboBox {
                    visible: session.demonstration && root.frames
                    textRole: "label"
                    valueRole: "id"
                    model: [
                        {id: "fps_gain", label: qsTr("Ganho de FPS")},
                        {id: "fps_p99_worse", label: qsTr("FPS maior, P99 pior")},
                        {id: "energy_down", label: qsTr("Menor consumo")},
                        {id: "fg_declared", label: qsTr("Frame Generation declarado")},
                        {id: "thin_coverage", label: qsTr("Cobertura baixa")},
                        {id: "losses", label: qsTr("Perdas")},
                        {id: "duration_mismatch", label: qsTr("Durações diferentes")},
                        {id: "dual_stream", label: qsTr("Múltiplos streams")},
                        {id: "no_power", label: qsTr("Sem potência")},
                        {id: "unknown_cfg", label: qsTr("Configuração desconhecida")}
                    ]
                    currentIndex: -1
                    displayText: currentIndex < 0 ? qsTr("Cenários de demonstração") : currentText
                    onActivated: session.compareFrames("demo:" + currentValue, "demo:" + currentValue, "", "", 0, 0, 0, 0)
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: root.frames
                    GeometricButton { text: qsTr("Inverter A/B"); compact: true; onActivated: session.swapFrameCompare() }
                    GeometricButton {
                        text: qsTr("CSV")
                        compact: true
                        enabled: !!result.ok
                        onActivated: session.exportFrameCompare("/tmp/perflens-frame-compare.csv", "csv", true)
                    }
                    GeometricButton {
                        text: qsTr("JSON")
                        compact: true
                        enabled: !!result.ok
                        onActivated: session.exportFrameCompare("/tmp/perflens-frame-compare.json", "json", true)
                    }
                }

                Text {
                    visible: root.frames && text.length > 0
                    text: (result.findings || []).join(" · ")
                    color: Theme.text
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.body
                }

                Text {
                    visible: root.frames && !session.compareBusy && !result.ok && !!result.error
                    text: qsTr("Comparação indisponível")
                    color: Theme.warning
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.body
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: root.frames && !!result.ok
                    Repeater {
                        model: [result.a || {}, result.b || {}]
                        GeometricPanel {
                            Layout.fillWidth: true
                            Layout.preferredHeight: sideBody.implicitHeight + 2 * Theme.space12
                            padding: Theme.space12
                            cut: 14
                            ColumnLayout {
                                id: sideBody
                                width: parent.width
                                Text {
                                    text: index === 0 ? "A" : "B"
                                    color: index === 0 ? Theme.accent : Theme.contrast
                                    font.family: Theme.fontDisplay
                                    font.pixelSize: 22
                                }
                                Text {
                                    text: modelData.name || "—"
                                    color: Theme.text
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                                Text {
                                    text: qsTr("Cobertura %1 · %2 apresentações · %3 perdas")
                                          .arg(Format.percent(modelData.coverage))
                                          .arg(Format.number(modelData.presentations, 0))
                                          .arg(Format.number(modelData.losses, 0))
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    visible: root.frames && (result.metrics || []).length > 0
                    Layout.fillWidth: true
                    ComparisonCell { label: qsTr("Métrica"); heading: true; Layout.preferredWidth: 250 }
                    ComparisonCell { label: "A"; heading: true }
                    ComparisonCell { label: "B"; heading: true }
                    ComparisonCell { label: qsTr("Diferença"); heading: true }
                }
                Repeater {
                    model: root.frames ? (result.metrics || []) : []
                    RowLayout {
                        Layout.fillWidth: true
                        ComparisonCell { label: Format.metricName(modelData.id); Layout.preferredWidth: 250 }
                        ComparisonCell { label: root.metricValue(modelData.a, modelData) }
                        ComparisonCell { label: root.metricValue(modelData.b, modelData) }
                        ComparisonCell {
                            label: (modelData.id === "coverage" ? Format.measure(modelData.abs == null ? undefined : modelData.abs * 100, qsTr("p.p."))
                                                                 : root.metricValue(modelData.abs, modelData))
                                   + (modelData.pct == null ? "" : "  (" + Format.measure(modelData.pct, "%") + ")")
                        }
                        HoverHandler { id: metricHover }
                        ToolTip.visible: metricHover.hovered && !!modelData.note
                        ToolTip.text: modelData.note || ""
                    }
                }

                Canvas {
                    id: hist
                    visible: root.frames && ((result.hist || {}).densityA || []).length > 0
                    Layout.fillWidth: true
                    height: 88
                    onPaint: {
                        const c = getContext("2d")
                        c.reset()
                        const w = width, h = height
                        c.fillStyle = Theme.surface
                        c.fillRect(0, 0, w, h)
                        const da = (result.hist || {}).densityA || []
                        const db = (result.hist || {}).densityB || []
                        const n = Math.max(da.length, db.length)
                        if (!n) return
                        const bw = w / n
                        let m = 0.001
                        for (let i = 0; i < n; ++i) {
                            m = Math.max(m, da[i] || 0, db[i] || 0)
                        }
                        for (let i = 0; i < n; ++i) {
                            const ha = (da[i] || 0) / m * (h - 4)
                            const hb = (db[i] || 0) / m * (h - 4)
                            c.fillStyle = Theme.accent
                            c.fillRect(i * bw + 1, h - ha, bw * 0.4, ha)
                            c.fillStyle = Theme.contrast
                            c.fillRect(i * bw + bw * 0.45, h - hb, bw * 0.4, hb)
                        }
                    }
                    Connections {
                        target: session
                        function onCompareChanged() { hist.requestPaint() }
                    }
                }

                TelemetryChart {
                    visible: root.frames && ((result.a && result.a.ft) || []).length > 1
                    Layout.fillWidth: true
                    title: qsTr("Frametime")
                    values: (result.a && result.a.ft) || []
                    times: (result.a && result.a.t) || []
                    available: ((result.a && result.a.ft) || []).length > 1
                    percentScale: false
                    unit: "ms"
                    stroke: Theme.seriesA
                    compact: true
                }
                TelemetryChart {
                    visible: root.frames && ((result.b && result.b.ft) || []).length > 1
                    Layout.fillWidth: true
                    title: qsTr("Frametime")
                    values: (result.b && result.b.ft) || []
                    times: (result.b && result.b.t) || []
                    available: ((result.b && result.b.ft) || []).length > 1
                    percentScale: false
                    unit: "ms"
                    stroke: Theme.seriesB
                    compact: true
                }

                GeometricButton {
                    id: technical
                    visible: root.frames && ((result.comparability || []).length > 0 || !!result.limitations)
                    text: checked ? qsTr("Ocultar detalhes") : qsTr("Detalhes da comparação")
                    compact: true
                    onActivated: checked = !checked
                }
                Text {
                    visible: technical.visible && technical.checked && !!result.ok
                    text: qsTr("FPS calculado pelo intervalo médio entre apresentações. Distribuições usam as mesmas faixas.")
                    color: Theme.textSecondary
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                Repeater {
                    model: technical.checked && root.frames ? (result.comparability || []) : []
                    Text {
                        text: root.contextLabel(modelData.field) + "  " + root.contextValue(modelData.field, modelData.a)
                              + "  |  " + root.contextValue(modelData.field, modelData.b)
                              + "  ·  " + (({same: qsTr("Igual"), different: qsTr("Diferente")})[modelData.status] || qsTr("Desconhecido"))
                        color: modelData.status === "different" ? Theme.accent : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }

                Text {
                    visible: !root.frames && text.length > 0
                    text: result.limitations || ""
                    color: Theme.textSecondary
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.meta
                }

                RowLayout {
                    visible: !root.frames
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
                                model: result.rows || []
                                Text {
                                    text: Format.metricName(modelData.metric) + "  " + Format.number(modelData.aMean, 2)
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
                                model: result.rows || []
                                Text {
                                    text: Format.metricName(modelData.metric) + "  " + Format.number(modelData.bMean, 2)
                                          + (modelData.relValid ? "  Δ " + Format.number(modelData.abs, 2) : "")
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
                    visible: !root.frames
                    text: I18n.envDiffs + ": " + ((result.diffs || []).join(" · ") || I18n.noneIdentified)
                    color: Theme.textSecondary
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                }

                Text {
                    visible: root.frames && technical.checked && text.length > 0
                    text: result.limitations || ""
                    color: Theme.textSecondary
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                }

                RowLayout {
                    visible: !root.frames
                    GeometricButton { text: I18n.relative; compact: true; onActivated: session.compare(root.a, root.b, "relative") }
                    GeometricButton { text: I18n.normalized; compact: true; onActivated: session.compare(root.a, root.b, "normalized") }
                }
            }
        }
    }
}
