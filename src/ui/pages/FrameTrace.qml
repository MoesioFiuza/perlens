import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import PerfLens
import "../Format.js" as Format

FocusScope {
    id: root
    objectName: "frameTracePage"
    signal closed()
    readonly property var view: frameTrace.view
    readonly property var stats: view.stats || ({})
    readonly property var setup: frameTrace.launcher
    readonly property var currentStream: {
        const key = frameTrace.selected
        const list = frameTrace.streams || []
        for (let i = 0; i < list.length; ++i)
            if (list[i].key === key) return list[i]
        return ({})
    }
    readonly property bool replay: frameTrace.source !== ""
    readonly property bool hasRange: view.to !== undefined && view.to > view.from
    readonly property bool windowVisible: Window.window !== null && Window.window.visibility !== Window.Minimized
    readonly property bool compact: width < 1180
    readonly property string phase: view.phase || ""
    readonly property bool analyzing: ["capture", "quiet", "ended", "degraded", "demo", "replay",
                                       "replay_open", "replay_incomplete", "replay_interrupted"].indexOf(phase) >= 0
    readonly property bool alert: phase === "degraded" || phase === "ended" || phase === "replay_interrupted"
    property real reference: 0
    property real manualScale: 0
    property bool details: false
    property bool config: false
    property bool extra: false
    property int windowSeconds: 5
    property real cursor: -1
    property var pickedEvent: ({})
    readonly property var investigation: frameTrace.investigation || ({})
    readonly property bool investigating: investigation.open === true
    palette.button: Theme.surface
    palette.buttonText: Theme.text
    palette.base: Theme.surface
    palette.text: Theme.text
    palette.window: Theme.background
    palette.windowText: Theme.text
    palette.highlight: Theme.hover
    palette.highlightedText: Theme.text

    function value(n, places) {
        return Format.number(n, places)
    }
    function presentResult(code) {
        if (code === undefined || code === null) return "—"
        return Number(code) === 0 ? qsTr("Sucesso") : String(code)
    }
    function flagText(flags) {
        if (!flags) return ""
        const names = []
        if (flags & 1) names.push(qsTr("Truncado"))
        if (flags & 2) names.push(qsTr("Resultados individuais"))
        if (flags & 4) names.push(qsTr("Tempos amostrados"))
        if (flags & ~7) names.push(String(flags & ~7))
        return names.join(" · ")
    }
    function histPeak() {
        const bins = stats.hist || []
        let peak = 1
        for (let i = 0; i < bins.length; ++i) peak = Math.max(peak, bins[i])
        return peak
    }
    function eventType(kind) {
        return [qsTr("Pico isolado"), qsTr("Sequência lenta"), qsTr("Degradação sustentada"),
                qsTr("Descontinuidade"), qsTr("Perda de captura"), qsTr("Novo stream"),
                qsTr("Inatividade"), qsTr("Retomada"), qsTr("Fim do processo"),
                qsTr("Fronteira de gravação"), qsTr("Marcador da sessão")][kind] || "—"
    }
    function eventTone(kind) { return kind === 3 || kind === 4 || kind === 9 ? "gap" : "event" }
    function scope() {
        if (view.exact) return qsTr("Intervalo exato")
        if (view.limited) return qsTr("Histórico retido no intervalo")
        if (view.following === false) return qsTr("Intervalo selecionado")
        return windowSeconds ? qsTr("Últimos %1 s").arg(windowSeconds) : qsTr("Stream completo")
    }
    function closePage() {
        const destination = replay ? "library" : ""
        session.setOverlay(destination)
        closed()
    }
    function pan(by) {
        if (!hasRange) return
        const span = view.to - view.from
        const first = Math.max(view.oldest, Math.min(view.latest - span, view.from + by * span))
        frameTrace.navigate(first, first + span)
    }
    function zoomBy(fraction, center) {
        if (!hasRange) return
        const span = (view.to - view.from) * fraction
        const left = Math.max(view.oldest, center - span / 2)
        frameTrace.navigate(left, Math.min(view.latest + 0.000001, left + span))
    }
    function moveCursor(direction) {
        if (!hasRange) return
        const step = (view.to - view.from) / 100
        cursor = cursor < view.from || cursor > view.to ? (view.from + view.to) / 2
                 : Math.max(view.from, Math.min(view.to, cursor + direction * step))
        pickedEvent = ({})
        frameTrace.inspect(cursor)
    }
    function jumpEvent(row) {
        pickedEvent = row
        cursor = row.start
        frameTrace.inspect(row.start)
        frameTrace.navigate(Math.max(view.oldest, row.start - 0.75),
                            Math.min(view.latest + 0.000001, row.start + 0.75 + (row.duration || 0) / 1000))
    }
    function supportLabel(s) {
        return ({consistent: qsTr("Evidências consistentes"), partial: qsTr("Evidências parciais"),
                 insufficient: qsTr("Evidências insuficientes"),
                 contradictory: qsTr("Evidências contraditórias")})[s] || "—"
    }
    function chartTitle(id) {
        return ({"frametime.ms": qsTr("Frametime"), "gpu.utilization": qsTr("GPU"),
                 "cpu.utilization": qsTr("CPU"), "cpu.frequency": qsTr("Frequência da CPU"),
                 "gpu.clock.sclk": qsTr("Frequência da GPU"),
                 "memory.used_ratio": qsTr("RAM"), "vram.used_ratio": qsTr("VRAM"),
                 "memory.used_bytes": qsTr("RAM usada"), "vram.used_bytes": qsTr("VRAM usada"),
                 "storage.read_bytes_per_s": qsTr("Leitura"), "storage.write_bytes_per_s": qsTr("Escrita"),
                 "cpu.pressure.some.avg10": qsTr("PSI CPU"),
                 "memory.pressure.some.avg10": qsTr("PSI memória"),
                 "storage.pressure.some.avg10": qsTr("PSI armazenamento"),
                 "gpu.temperature": qsTr("Temperatura da GPU"),
                 "cpu.temperature.package": qsTr("Temperatura da CPU"),
                 "gpu.power": qsTr("Potência da GPU"),
                 "cpu.energy.package_watts": qsTr("Potência da CPU"),
                 "gtt.used_ratio": qsTr("GTT")})[id] || Format.metricName(id)
    }
    onWindowVisibleChanged: frameTrace.setActive(windowVisible)
    Component.onCompleted: {
        frameTrace.setActive(windowVisible)
        picker.forceActiveFocus(Qt.OtherFocusReason)
    }
    Component.onDestruction: frameTrace.setActive(false)

    component Mono: Label {
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        color: Theme.textSecondary
    }
    component Field: ColumnLayout {
        property string label: ""
        property string content: "—"
        spacing: 1
        Mono { text: parent.label; font.letterSpacing: 0.8 }
        Label {
            text: parent.content
            color: Theme.text
            font.family: Theme.fontMono
            font.pixelSize: Theme.body
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space12

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space12
            ColumnLayout {
                Layout.minimumWidth: 0
                Layout.preferredWidth: 205
                spacing: 0
                Label {
                    text: qsTr("Frame Trace")
                    color: Theme.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: Theme.subtitle
                    font.bold: true
                    font.capitalization: Font.AllUppercase
                }
                Mono {
                    text: view.state || qsTr("Consultando")
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: root.alert ? Theme.accent : Theme.textSecondary
                }
            }
            Flow {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: Theme.space8
                GeometricButton { compact: true; text: qsTr("Sessões"); onActivated: session.setOverlay("library") }
                GeometricButton { compact: true; text: qsTr("Capture Hub"); onActivated: session.setOverlay("hub") }
                GeometricButton {
                    compact: true
                    text: qsTr("Comparar")
                    onActivated: {
                        if (session.demonstration)
                            session.compareFrames("demo:fps_gain", "demo:fps_gain", "", "", 0, 0, 0, 0)
                        else if (frameTrace.source.length)
                            sessionLibrary.compareSession(frameTrace.source, frameTrace.selected)
                        else
                            session.setOverlay("library")
                    }
                }
                GeometricButton {
                    visible: root.replay
                    compact: true
                    text: session.demonstration ? qsTr("Demo") : qsTr("Live")
                    onActivated: frameTrace.setSource("")
                }
                GeometricButton {
                    compact: true
                    text: qsTr("Investigar")
                    enabled: root.pickedEvent.start !== undefined && root.analyzing
                    checked: root.investigating
                    onActivated: {
                        if (root.investigating) frameTrace.closeInvestigation()
                        else frameTrace.investigate(root.pickedEvent.start, root.pickedEvent.duration || 1,
                                                    root.pickedEvent.kind || 0, 5)
                    }
                }
                GeometricButton {
                    compact: true
                    text: qsTr("Configuração")
                    checked: root.config
                    onActivated: root.config = !root.config
                }
            }
            GeometricButton { compact: true; text: I18n.close; onActivated: root.closePage() }
        }

        ColumnLayout {
            visible: root.config
            Layout.fillWidth: true
            spacing: Theme.space8
            GeometricButton {
                compact: true
                text: settings.graphicProfile ? qsTr("Perfil gráfico ativo") : qsTr("Perfil gráfico")
                checked: settings.graphicProfile
                onActivated: settings.graphicProfile = !settings.graphicProfile
                ToolTip.visible: graphicHover.hovered
                ToolTip.text: qsTr("Intervalo de coleta: 250 ms.")
                HoverHandler { id: graphicHover }
            }
            Mono {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: !session.demonstration && text.length > 0
                text: !setup.supported ? qsTr("Captura nativa indisponível.")
                      : !setup.socket ? qsTr("Relance o PerfLens com o comando abaixo.")
                      : ""
            }
            Repeater {
                model: [
                    {label: qsTr("Relançar"), command: setup.relaunch},
                    {label: qsTr("Aplicação nativa"), command: setup.native},
                    {label: qsTr("Steam"), command: setup.steam},
                    {label: qsTr("Steam · GameMode"), command: setup.gameMode}
                ]
                RowLayout {
                    required property var modelData
                    visible: !!modelData.command && (!session.demonstration || modelData.command === setup.relaunch)
                    Layout.fillWidth: true
                    TextField {
                        Layout.fillWidth: true
                        readOnly: true
                        selectByMouse: true
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.meta
                        text: modelData.command || ""
                        Accessible.name: modelData.label
                        ToolTip.visible: hovered
                        ToolTip.text: modelData.label
                    }
                    GeometricButton { compact: true; text: qsTr("Copiar"); onActivated: frameTrace.copy(modelData.command) }
                }
            }
            RowLayout {
                Mono {
                    text: qsTr("Limiar")
                    ToolTip.visible: thresholdHover.hovered
                    ToolTip.text: qsTr("Limiar absoluto em milissegundos. Critérios relativos à mediana e ao MAD permanecem ativos.")
                    HoverHandler { id: thresholdHover }
                }
                SpinBox {
                    from: 5; to: 250; editable: true
                    value: frameTrace.threshold
                    onValueModified: frameTrace.setThreshold(value)
                    Accessible.name: qsTr("Limiar absoluto em milissegundos")
                }
                Mono { text: qsTr("%1 ms").arg(frameTrace.threshold) }
            }
        }

        Item {
            visible: !root.analyzing
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - Theme.space32, 560)
                spacing: Theme.space16
                BrandMark { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 56; Layout.preferredHeight: 56 }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: !phase ? qsTr("Consultando")
                          : phase === "waiting" ? qsTr("Aguardando aplicação")
                          : phase === "select" ? qsTr("Selecione a aplicação")
                          : phase === "empty" ? qsTr("Sem dados de frames")
                          : phase === "unavailable" ? qsTr("Receptor indisponível")
                          : qsTr("Captura desativada")
                    color: Theme.text
                    font.family: Theme.fontDisplay
                    font.pixelSize: Theme.subtitle
                    font.capitalization: Font.AllUppercase
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: Theme.space8
                    GeometricButton {
                        visible: phase === "disabled" || phase === "unavailable"
                        text: qsTr("Preparar captura")
                        onActivated: root.config = true
                    }
                    GeometricButton {
                        visible: phase === "waiting" && !!setup.native
                        text: qsTr("Copiar comando")
                        onActivated: frameTrace.copy(setup.steam || setup.native)
                    }
                    GeometricButton {
                        text: qsTr("Capture Hub")
                        onActivated: session.setOverlay("hub")
                    }
                    GeometricButton {
                        text: qsTr("Abrir sessão")
                        onActivated: session.setOverlay("library")
                    }
                }
                StreamPicker {
                    id: idlePicker
                    visible: phase === "select"
                    Layout.alignment: Qt.AlignHCenter
                }
            }
        }

        Flickable {
            visible: root.analyzing
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: analyze.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ColumnLayout {
                id: analyze
                width: parent.width
                spacing: Theme.space8

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space12
                Mono { text: qsTr("Aplicação"); font.letterSpacing: 1.2 }
                StreamPicker { id: picker; objectName: "frameTraceStreams"; Layout.maximumWidth: root.compact ? parent.width : 420 }
                Item { Layout.fillWidth: true }
                GeometricButton {
                    compact: true
                    visible: root.replay
                    text: qsTr("Quantis exatos")
                    enabled: root.hasRange
                    onActivated: frameTrace.exact()
                }
                GeometricButton {
                    compact: true
                    visible: !root.compact
                    text: qsTr("Métricas")
                    checked: root.extra
                    onActivated: root.extra = !root.extra
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 0
                Repeater {
                    model: [
                        {label: qsTr("FPS médio"), data: stats.fps, unit: qsTr("FPS"), places: 1, accent: false},
                        {label: qsTr("1% Low"), data: stats.low1, unit: qsTr("FPS"), places: 1, accent: false},
                        {label: qsTr("Frametime P99"), data: stats.p99, unit: qsTr("ms"), places: 2, accent: false},
                        {label: qsTr("Eventos"), data: view.eventCount, unit: "", places: 0, accent: true}
                    ]
                    Item {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        Layout.preferredHeight: col.implicitHeight
                        Rectangle {
                            visible: index > 0
                            width: 1
                            height: parent.height - 6
                            anchors.verticalCenter: parent.verticalCenter
                            color: Theme.structure
                        }
                        ColumnLayout {
                            id: col
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: index ? Theme.space16 : 0
                            spacing: 0
                            Label {
                                text: modelData.label
                                color: Theme.textSecondary
                                font.family: Theme.fontUi
                                font.pixelSize: 13
                                font.letterSpacing: 1.4
                                font.capitalization: Font.AllUppercase
                            }
                            Row {
                                spacing: 8
                                Label {
                                    text: root.value(modelData.data, modelData.places)
                                    color: modelData.accent && modelData.data > 0 ? Theme.accent : Theme.text
                                    font.family: Theme.fontMono
                                    font.pixelSize: 34
                                    font.weight: Font.Medium
                                    font.preferShaping: false
                                }
                                Label {
                                    visible: !!modelData.unit && modelData.data !== undefined
                                    text: modelData.unit
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: Theme.meta
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 8
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Mono {
                    Layout.fillWidth: true
                    text: root.scope()
                          + (view.exactError ? "  ·  " + view.exactError : "")
                          + (stats.n >= 100 && stats.n < 1000 ? "  ·  " + qsTr("Cauda com poucas amostras") : "")
                }
                GeometricButton {
                    compact: true
                    visible: root.compact
                    text: qsTr("Métricas")
                    checked: root.extra
                    onActivated: root.extra = !root.extra
                }
            }
            Mono {
                visible: root.extra
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Média %1  ·  mediana %2  ·  mín %3  ·  máx %4  ·  P95 %5  ·  P99,9 %6  ·  0,1% Low %7  ·  desvio %8  ·  MAD %9  ·  %10 intervalos")
                    .arg(root.value(stats.mean, 2)).arg(root.value(stats.median, 2)).arg(root.value(stats.min, 2))
                    .arg(root.value(stats.max, 2)).arg(root.value(stats.p95, 2)).arg(root.value(stats.p999, 2))
                    .arg(root.value(stats.low01, 2)).arg(root.value(stats.deviation, 2)).arg(root.value(stats.mad, 2))
                    .arg(stats.n || 0)
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space8
                Repeater {
                    model: [1, 5, 10, 30, 60, 0]
                    GeometricButton {
                        required property int modelData
                        compact: true
                        text: modelData ? qsTr("%1 s").arg(modelData) : qsTr("Completo")
                        checked: view.following !== false && root.windowSeconds === modelData
                        onActivated: { root.windowSeconds = modelData; root.cursor = -1; root.pickedEvent = ({}); frameTrace.follow(modelData) }
                    }
                }
                Item { Layout.fillWidth: true; visible: !root.compact }
                GeometricButton { compact: true; text: qsTr("Anterior"); onActivated: root.pan(-0.5) }
                GeometricButton { compact: true; text: qsTr("Próximo"); onActivated: root.pan(0.5) }
                GeometricButton { compact: true; text: qsTr("Reduzir"); onActivated: root.zoomBy(2, (view.from + view.to) / 2) }
                GeometricButton { compact: true; text: qsTr("Ampliar"); onActivated: root.zoomBy(0.5, (view.from + view.to) / 2) }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space8
                GeometricButton {
                    compact: true
                    text: qsTr("Acompanhar")
                    checked: view.following !== false
                    onActivated: { root.cursor = -1; root.pickedEvent = ({}); frameTrace.follow(root.windowSeconds) }
                }
                ComboBox {
                    id: referenceBox
                    implicitWidth: Math.max(168, contentItem.implicitWidth + 36)
                    model: [qsTr("Referência"), "30 FPS", "60 FPS", "120 FPS", "144 FPS", "165 FPS", "240 FPS"]
                    Accessible.name: qsTr("Referência de FPS")
                    onActivated: index => root.reference = index ? 1000 / Number(currentText.split(" ")[0]) : 0
                }
                ComboBox {
                    implicitWidth: 148
                    model: [qsTr("Escala auto"), "8 ms", "17 ms", "33 ms", "50 ms", "100 ms"]
                    Accessible.name: qsTr("Escala vertical")
                    onActivated: index => root.manualScale = index ? Number(currentText.split(" ")[0]) : 0
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.minimumHeight: 220
                Layout.preferredHeight: root.compact
                    ? Math.min(210, Math.max(160, root.height * 0.26))
                    : Math.min(520, Math.max(280, root.height * 0.38))
                color: Theme.surface
                border.color: Theme.structure
                clip: true
                Canvas {
                    id: chart
                    objectName: "frameTraceChart"
                    anchors.fill: parent
                    anchors.bottomMargin: 22
                    activeFocusOnTab: true
                    Accessible.name: qsTr("Frametime. Intervalo entre entradas de vkQueuePresentKHR; não é tempo de GPU nem de exibição.")
                    Keys.onLeftPressed: root.moveCursor(-1)
                    Keys.onRightPressed: root.moveCursor(1)
                    property var snapshot: root.view
                    property color fg: Theme.textSecondary
                    property color line: Theme.contrast
                    property color grid: Theme.grid
                    property color red: Theme.accent
                    property color axis: Theme.structure
                    property real startX: -1
                    property real endX: -1
                    property real cursorTime: root.cursor
                    property real targetMs: root.reference
                    property real fixedMs: root.manualScale
                    property real markStart: root.pickedEvent.start !== undefined ? root.pickedEvent.start : -1
                    property real markDuration: root.pickedEvent.duration || 0
                    property int paintCount: 0
                    property real paintMs: 0
                    readonly property real plotLeft: 64
                    readonly property real plotRight: width - 24
                    readonly property real plotBottom: height - 32
                    readonly property real plotTop: 20
                    function timeAt(px) {
                        return snapshot.from + Math.max(0, Math.min(1, (px - plotLeft) / (plotRight - plotLeft))) * (snapshot.to - snapshot.from)
                    }
                    onSnapshotChanged: requestPaint()
                    onFgChanged: requestPaint()
                    onCursorTimeChanged: requestPaint()
                    onTargetMsChanged: requestPaint()
                    onFixedMsChanged: requestPaint()
                    onMarkStartChanged: requestPaint()
                    onEndXChanged: requestPaint()
                    onPaint: {
                        const started = Date.now()
                        const c = getContext("2d")
                        c.reset()
                        c.clearRect(0, 0, width, height)
                        if (!root.hasRange) return
                        const left = plotLeft, right = plotRight, top = plotTop, bottom = plotBottom
                        const max = fixedMs > 0 ? fixedMs : Math.max(8, (snapshot.peak || 0) * 1.12, targetMs * 1.1)
                        const x = t => left + (t - snapshot.from) / (snapshot.to - snapshot.from) * (right - left)
                        const y = ms => bottom - ms / max * (bottom - top)
                        c.font = "12px " + Theme.fontMono
                        const draw = (x1, y1, x2, y2, col, dash) => {
                            c.strokeStyle = col
                            c.setLineDash(dash || [])
                            c.beginPath(); c.moveTo(x1, y1); c.lineTo(x2, y2); c.stroke()
                            c.setLineDash([])
                        }
                        for (let i = 0; i <= 4; i++) {
                            const py = y(max * i / 4)
                            const px = left + (right - left) * i / 4
                            draw(left, py, right, py, grid)
                            if (i > 0 && i < 4) draw(px, top, px, bottom, grid)
                            c.fillStyle = fg
                            c.fillText(Format.number(max * i / 4, 0), 8, py + 4)
                            c.fillText(Format.number(snapshot.from + (snapshot.to - snapshot.from) * i / 4, 2), px - 18, bottom + 16)
                        }
                        draw(left, top, left, bottom, axis)
                        draw(left, bottom, right, bottom, axis)
                        c.fillText("ms", 8, 14)
                        c.fillText("s", right - 8, height - 4)
                        c.save(); c.beginPath(); c.rect(left, top, right - left, bottom - top); c.clip()
                        if (targetMs > 0) {
                            draw(left, y(targetMs), right, y(targetMs), fg, [5, 4])
                            c.fillStyle = fg
                            c.fillText(Math.round(1000 / targetMs) + " FPS", left + 6, y(targetMs) - 4)
                        }
                        if (markStart >= snapshot.from && markStart <= snapshot.to) {
                            c.globalAlpha = 0.12
                            c.fillStyle = red
                            c.fillRect(x(markStart), top, Math.max(2, x(markStart + markDuration / 1000) - x(markStart)), bottom - top)
                            c.globalAlpha = 1
                        }
                        c.fillStyle = line
                        c.strokeStyle = line
                        for (const p of (snapshot.plot || [])) {
                            const lo = y(p[1]); const hi = y(p[3])
                            c.fillRect(x(p[0]) - 1, lo - 1, 2, 2)
                            c.fillRect(x(p[2]) - 1, hi - 1, 2, 2)
                            if (p[0] === p[2] && p[1] !== p[3]) draw(x(p[0]), lo, x(p[2]), hi, line)
                        }
                        for (const e of (snapshot.events || [])) {
                            if (e.kind > 4 && e.kind !== 9 && e.kind !== 10) continue
                            const gap = e.kind === 3 || e.kind === 4 || e.kind >= 9
                            draw(x(e.start), top, x(e.start), bottom, gap ? fg : red, gap ? [3, 4] : [])
                        }
                        if (cursorTime >= snapshot.from && cursorTime <= snapshot.to)
                            draw(x(cursorTime), top, x(cursorTime), bottom, red)
                        if (startX >= 0 && endX >= 0) {
                            c.globalAlpha = 0.16; c.fillStyle = red
                            c.fillRect(Math.min(startX, endX), top, Math.abs(endX - startX), bottom - top)
                        }
                        c.restore()
                        paintCount++
                        paintMs += Date.now() - started
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: root.hasRange
                        onPressed: mouse => { chart.forceActiveFocus(); chart.startX = mouse.x; chart.endX = mouse.x }
                        onPositionChanged: mouse => { if (pressed) chart.endX = mouse.x }
                        onCanceled: { chart.startX = -1; chart.endX = -1 }
                        onReleased: mouse => {
                            if (Math.abs(mouse.x - chart.startX) > 6) {
                                frameTrace.navigate(chart.timeAt(Math.min(mouse.x, chart.startX)),
                                                    chart.timeAt(Math.max(mouse.x, chart.startX)))
                                root.cursor = -1
                                root.pickedEvent = ({})
                            } else {
                                root.cursor = chart.timeAt(mouse.x)
                                root.pickedEvent = ({})
                                frameTrace.inspect(root.cursor)
                            }
                            chart.startX = -1; chart.endX = -1
                        }
                        onWheel: wheel => {
                            root.zoomBy(wheel.angleDelta.y > 0 ? 0.7 : 1.4, chart.timeAt(wheel.x))
                            wheel.accepted = true
                        }
                    }
                }
                Item {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 22
                    anchors.leftMargin: 58
                    anchors.rightMargin: 16
                    Rectangle { anchors.fill: parent; color: Theme.background }
                    Rectangle {
                        visible: root.hasRange && view.latest > view.oldest
                        height: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(4, parent.width * (view.to - view.from) / Math.max(0.001, view.latest - view.oldest))
                        x: parent.width * (view.from - view.oldest) / Math.max(0.001, view.latest - view.oldest)
                        color: Theme.contrast
                    }
                }
                Mono {
                    anchors.centerIn: parent
                    visible: !root.hasRange
                    text: qsTr("Sem observações no intervalo")
                }
            }

            ColumnLayout {
                visible: root.investigating
                Layout.fillWidth: true
                spacing: Theme.space8
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space8
                    Mono { text: investigation.busy ? qsTr("Investigando") : qsTr("Investigação") }
                    Repeater {
                        model: [1, 3, 5, 10]
                        GeometricButton {
                            required property int modelData
                            compact: true
                            text: qsTr("%1 s").arg(modelData)
                            checked: investigation.window === modelData
                            onActivated: frameTrace.setInvestigationWindow(modelData)
                        }
                    }
                    Item { Layout.fillWidth: true }
                    GeometricButton { compact: true; text: qsTr("Fechar"); onActivated: frameTrace.closeInvestigation() }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.space8
                    Repeater {
                        model: investigation.series || []
                        GeometricButton {
                            required property var modelData
                            compact: true
                            text: root.chartTitle(modelData)
                            checked: !(investigation.visible || []).length
                                     || (investigation.visible || []).indexOf(modelData) >= 0
                            onActivated: frameTrace.toggleInvestigationSeries(modelData)
                        }
                    }
                }
                Mono {
                    visible: investigation.preliminary === true
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Contexto posterior incompleto")
                }
                Mono {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Antes mediana %1 ms  ·  evento %2  ·  depois %3%4")
                        .arg(root.value((investigation.before || {}).median, 2))
                        .arg(root.value((investigation.event || {}).median, 2))
                        .arg(root.value((investigation.after || {}).median, 2))
                        .arg(investigation.posteriorComplete ? "" : qsTr("  ·  preliminar"))
                }
                Repeater {
                    model: investigation.charts || []
                    TelemetryChart {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: 96
                        title: root.chartTitle(modelData.id) + (modelData.resolutionNs
                            ? qsTr("  ·  %1 ms").arg(Math.round(modelData.resolutionNs / 1e6)) : "")
                        values: modelData.values || []
                        times: modelData.times || []
                        available: (modelData.values || []).length > 1
                        percentScale: modelData.unit === "%"
                        unit: modelData.unit || ""
                        compact: true
                        domainStart: investigation.domainStart || 0
                        domainEnd: investigation.domainEnd || 0
                        cursorTime: Number(investigation.origin || 0) + (root.pickedEvent.start || 0) * 1e9
                        showCursor: true
                        markers: [Number(investigation.origin || 0) + (root.pickedEvent.start || 0) * 1e9]
                        emptyReason: modelData.limitation || qsTr("Sem série")
                    }
                }
                Repeater {
                    model: investigation.associations || []
                    Mono {
                        required property var modelData
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: Format.metricName(modelData.b, modelData.b) + qsTr(" · r %1 · ρ %2 · %3 pares · Cobertura %4")
                            .arg(root.value(modelData.pearson, 2))
                            .arg(root.value(modelData.spearman, 2))
                            .arg(modelData.pairs)
                            .arg(Format.percent(modelData.coverage))
                            + (modelData.lag ? qsTr(" · Defasagem %1").arg(Format.measure(modelData.lagSeconds * 1000, "ms", 0)) : "")
                    }
                }
                Repeater {
                    model: investigation.hypotheses || []
                    ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 2
                        Mono { text: modelData.title + "  ·  " + root.supportLabel(modelData.support) }
                        Mono {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: modelData.observation + "  ·  " + modelData.interpretation
                        }
                    }
                }
                Mono {
                    visible: !!(investigation.limitations || []).length
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: (investigation.limitations || []).slice(0, 4).join("  ·  ")
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: root.compact ? 1 : 2
                columnSpacing: Theme.space16
                rowSpacing: Theme.space8
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    spacing: 6
                    Mono {
                        text: qsTr("Distribuição  ·  %1").arg(stats.n || 0)
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Repeater {
                            model: ["<4", "4–7", "7–9", "9–17", "17–26", "26–34", "34–50", "50–100", "≥100"]
                            ColumnLayout {
                                required property int index
                                required property string modelData
                                Layout.fillWidth: true
                                spacing: 4
                                readonly property int n: (stats.hist || [])[index] || 0
                                Item {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 96
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: Math.max(8, parent.width * 0.7)
                                        height: 96 * (stats.n ? n / root.histPeak() : 0)
                                        color: Theme.seriesC
                                    }
                                }
                                Mono {
                                    Layout.alignment: Qt.AlignHCenter
                                    font.pixelSize: 10
                                    text: modelData
                                    ToolTip.visible: binHover.hovered
                                    ToolTip.text: qsTr("%1 intervalos").arg(n)
                                    HoverHandler { id: binHover }
                                }
                            }
                        }
                    }
                    Mono {
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                        text: qsTr("Mediana %1 ms  ·  P95 %2  ·  P99,9 %3  ·  0,1% Low %4")
                            .arg(root.value(stats.median, 2)).arg(root.value(stats.p95, 2))
                            .arg(root.value(stats.p999, 2)).arg(root.value(stats.low01, 2))
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    spacing: 6
                    Mono { text: qsTr("Eventos  ·  %1").arg(view.eventCount === undefined ? "—" : view.eventCount) }
                    ListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: count ? Math.min(168, count * 36) : 36
                        clip: true
                        model: view.events || []
                        delegate: Item {
                            required property var modelData
                            width: ListView.view.width
                            height: 36
                            Rectangle {
                                anchors.fill: parent
                                color: root.pickedEvent.start === modelData.start ? Theme.hover : "transparent"
                            }
                            Rectangle {
                                width: 6; height: 6; rotation: 45
                                anchors.verticalCenter: parent.verticalCenter
                                x: 4
                                color: root.eventTone(modelData.kind) === "gap" ? Theme.structure : Theme.accent
                            }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: 18
                                spacing: 1
                                Label {
                                    width: parent.width
                                    color: Theme.text
                                    font.family: Theme.fontMono
                                    font.pixelSize: Theme.meta
                                    elide: Text.ElideRight
                                    text: "+%1 s  ·  %2".arg(root.value(modelData.start, 2)).arg(root.eventType(modelData.kind))
                                }
                                Mono {
                                    visible: !!modelData.peak || !!modelData.n
                                    text: (modelData.peak ? root.value(modelData.peak, 1) + " ms" : "")
                                          + (modelData.n ? qsTr("  ·  %1 ms  ·  %2×").arg(root.value(modelData.duration, 0)).arg(root.value(modelData.severity, 1)) : "")
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: root.jumpEvent(modelData)
                            }
                        }
                        Mono {
                            visible: !(view.events || []).length
                            text: qsTr("Nenhum evento")
                        }
                    }
                }
            }

            GridLayout {
                visible: (!!view.inspect && view.inspect.time !== undefined) || root.pickedEvent.kind !== undefined
                Layout.fillWidth: true
                columns: root.compact ? 2 : 4
                columnSpacing: Theme.space16
                Field { label: qsTr("Tempo"); content: "+" + root.value((view.inspect || {}).time, 3) + " s"; visible: !!(view.inspect || {}).time }
                Field { label: qsTr("Sequência"); content: String((view.inspect || {}).seq || "—") }
                Field { label: qsTr("Frametime"); content: root.value((view.inspect || {}).interval, 2) + " ms" }
                Field {
                    label: qsTr("Duração da apresentação")
                    content: root.value((view.inspect || {}).duration, 2) + " ms"
                    ToolTip.visible: durationHover.hovered
                    ToolTip.text: qsTr("Tempo dentro de vkQueuePresentKHR. Distinto do frametime e do tempo de GPU.")
                    HoverHandler { id: durationHover }
                }
                Field {
                    label: qsTr("Resultado")
                    content: root.presentResult((view.inspect || {}).result)
                    ToolTip.visible: resultHover.hovered && (view.inspect || {}).result !== undefined
                    ToolTip.text: qsTr("VkResult %1").arg((view.inspect || {}).result)
                    HoverHandler { id: resultHover }
                }
                Field { label: qsTr("Fila / swapchain"); content: ((view.inspect || {}).queue || "—") + " / " + ((view.inspect || {}).swapchain || "—") }
                Field {
                    visible: !!(view.inspect || {}).flags
                    label: qsTr("Flags")
                    content: root.flagText((view.inspect || {}).flags)
                }
                Field {
                    visible: root.pickedEvent.threshold !== undefined
                    label: qsTr("Evidência")
                    content: qsTr("Limiar %1 ms · mediana %2 · MAD %3")
                        .arg(root.value(root.pickedEvent.threshold, 2))
                        .arg(root.value(root.pickedEvent.median, 2))
                        .arg(root.value(root.pickedEvent.mad, 2))
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space16
                Mono {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: qsTr("%1 apresentações · Cobertura %2")
                        .arg(Format.number(view.streamCount ?? currentStream.count, 0))
                        .arg(Format.percent(view.coverage))
                    ToolTip.visible: qualityHover.hovered
                    ToolTip.text: qsTr("Frametime: intervalo entre entradas de vkQueuePresentKHR, não tempo de GPU. Lacunas e perdas do produtor não são somadas.")
                    HoverHandler { id: qualityHover }
                }
                Item { Layout.fillWidth: true }
                GeometricButton {
                    compact: true
                    text: qsTr("Detalhes")
                    checked: root.details
                    onActivated: root.details = !root.details
                }
            }
            Mono {
                visible: root.details
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("%1 intervalos válidos · %2 descontinuidades · %3 lacunas · %4 perdas do produtor · %5 gravações descartadas")
                    .arg(Format.number(view.validCount ?? stats.n, 0)).arg(Format.number(view.boundaries, 0))
                    .arg(Format.number(view.missing, 0)).arg(Format.number(view.producerDrops, 0)).arg(Format.number(view.writerDrops, 0))
                    + "\n" + qsTr("%1 recebidas · %2 persistidas · %3 rejeitadas · %4 excluídas")
                    .arg(Format.number(view.received, 0)).arg(Format.number(view.persisted, 0))
                    .arg(Format.number(view.invalid, 0)).arg(Format.number(view.excluded, 0))
                    + "\n" + qsTr("%1 datagramas · %2 credenciais · %3 identidade · %4 protocolo")
                    .arg(Format.number(view.datagrams, 0)).arg(Format.number(view.badCred, 0))
                    .arg(Format.number(view.identityMismatch, 0)).arg(Format.number(view.protocolError, 0))
            }
            Mono {
                visible: root.details && !!view.writer
                text: qsTr("Gravação: %1").arg(({recording: I18n.rec, paused: qsTr("Pausada"),
                            failed: qsTr("Falha"), finalizing: I18n.finalizing})[view.writer] || qsTr("Inativa"))
            }
            Mono {
                visible: view.limited === true || view.historyLimited === true || view.eventLimited === true
                    text: qsTr("Histórico limitado")
            }
            }
        }
    }

    component StreamPicker: Item {
        id: pick
        implicitWidth: Math.min(420, Math.max(240, labelCol.implicitWidth + 24))
        implicitHeight: 36
        Accessible.role: Accessible.ComboBox
        Accessible.name: qsTr("Aplicação")
        activeFocusOnTab: true
        Keys.onReturnPressed: menu.open()
        Keys.onSpacePressed: menu.open()
        ShapeFrame {
            anchors.fill: parent
            cut: 6
            fill: pickHover.containsMouse || pick.activeFocus ? Theme.hover : Theme.surface
            stroke: pick.activeFocus ? Theme.focus : Theme.structure
        }
        Column {
            id: labelCol
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 10
            Label {
                width: parent.width
                text: root.currentStream.name || qsTr("Selecione uma aplicação")
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: 16
                font.bold: true
                elide: Text.ElideRight
            }
        }
        MouseArea {
            id: pickHover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: menu.open()
        }
        ToolTip.visible: pickHover.containsMouse && !!root.currentStream.identity
        ToolTip.text: (root.currentStream.summary || root.currentStream.identity || "")
        Popup {
            id: menu
            y: pick.height + 4
            width: Math.max(pick.width, 320)
            padding: 4
            palette.window: Theme.background
            background: Rectangle { color: Theme.background; border.color: Theme.structure }
            contentItem: ListView {
                clip: true
                implicitHeight: Math.min(240, contentHeight)
                model: frameTrace.streams
                delegate: ItemDelegate {
                    required property int index
                    readonly property var row: frameTrace.streams[index] || ({})
                    width: ListView.view.width
                    highlighted: row.key === frameTrace.selected
                    contentItem: Column {
                        Label {
                            visible: !!row.group
                            text: row.group
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                            font.bold: true
                        }
                        Label {
                            text: row.name || ""
                            color: Theme.text
                            font.family: Theme.fontDisplay
                            font.pixelSize: 16
                        }
                        Label {
                            text: (row.summary || "") + (row.state ? "  ·  " + row.state : "")
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: 11
                        }
                    }
                    onClicked: {
                        root.cursor = -1
                        root.pickedEvent = ({})
                        frameTrace.select(row.key)
                        menu.close()
                    }
                }
            }
        }
    }
}
