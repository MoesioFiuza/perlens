import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

Rectangle {
    id: root
    objectName: "performanceComparisonPage"
    color: Theme.background
    readonly property var model: performanceComparison
    readonly property var entries: model.entries
    property int tab: 1
    property var hidden: ({})
    property string chartId: "frametime.ms"
    property bool normalized: false
    property bool separate: false
    property string yMode: "full"
    property real viewStart: 0
    property real viewEnd: 0
    property real yManualLo: 0
    property real yManualHi: 40
    property var fpsGuides: ({30: false, 60: true, 90: false, 120: false, 144: false})
    property real inspectX: Number.NaN
    property real inspectY: Number.NaN
    readonly property var colors: [Theme.accent, Theme.text, Theme.dark ? "#67C7DC" : "#126478",
        Theme.dark ? "#EBC268" : "#805700", Theme.dark ? "#C9A1E6" : "#763A95", Theme.dark ? "#87C998" : "#326B48"]
    readonly property var patterns: [[], [10,4], [3,3], [9,3,2,3], [2,3,2,7], [14,5,4,5]]
    readonly property var overview: ["fps.mean","fps.1pct_low","frametime.p99","events.per_min","gpu.power.mean"]
    readonly property var groups: [
        {name: qsTr("Fluidez"), ids: ["fps.mean","fps.1pct_low","fps.0.1pct_low","frametime.mean","frametime.median","frametime.p95","frametime.p99","frametime.p99.9"]},
        {name: qsTr("Estabilidade"), ids: ["frametime.stddev","frametime.mad","events.per_min","time.above_16ms","time.above_16ms.ratio","time.above_25ms","time.above_25ms.ratio","time.above_33ms","time.above_33ms.ratio","target.above","target.above.ratio","gaps","losses","presentations","coverage","coverage.capture"]},
        {name: qsTr("CPU"), ids: ["cpu.utilization","cpu.frequency","cpu.temperature.package","cpu.temperature.package.max","cpu.power.mean","cpu.power.max","cpu.energy","cpu.pressure.some.avg10"]},
        {name: qsTr("GPU"), ids: ["gpu.utilization","gpu.clock.sclk","gpu.clock.mclk","gpu.power.mean","gpu.power.max","gpu.energy","gpu.temperature","gpu.temperature.max","gpu.temperature.junction","gpu.temperature.junction.max","vram.used_bytes","vram.used_ratio"]},
        {name: qsTr("Memória"), ids: ["memory.used_bytes","memory.used_ratio","memory.swap_used_bytes","memory.swap_ratio","memory.pressure.some.avg10"]},
        {name: qsTr("Armazenamento"), ids: ["storage.read_bytes_per_s","storage.write_bytes_per_s","storage.read_iops","storage.write_iops","storage.pressure.some.avg10"]},
        {name: qsTr("Energia"), ids: ["gpu.presents_per_j","gpu.j_per_present","coverage.energy"]}
    ]
    readonly property var names: ({
        "fps.mean": qsTr("FPS médio"), "fps.1pct_low": qsTr("1% Low"), "fps.0.1pct_low": qsTr("0,1% Low"),
        "frametime.mean": qsTr("Frametime médio"), "frametime.median": qsTr("Frametime mediano"),
        "frametime.p95": qsTr("Frametime P95"), "frametime.p99": qsTr("Frametime P99"), "frametime.p99.9": qsTr("Frametime P99,9"),
        "frametime.stddev": qsTr("Dispersão de frametime"), "frametime.mad": qsTr("MAD de frametime"),
        "events.per_min": qsTr("Eventos/min"), "time.above_16ms": qsTr("Tempo acima de 16,67 ms"),
        "time.above_25ms": qsTr("Tempo acima de 25 ms"), "time.above_33ms": qsTr("Tempo acima de 33,33 ms"),
        "gaps": qsTr("Descontinuidades"), "losses": qsTr("Perdas de captura"), "presentations": qsTr("Intervalos válidos"),
        "coverage": qsTr("Cobertura temporal"), "coverage.capture": qsTr("Cobertura de captura"),
        "coverage.energy": qsTr("Cobertura energética"), "target.within": qsTr("Intervalos na meta"),
        "target.time_within": qsTr("Tempo na meta"), "target.above": qsTr("Tempo acima da meta"),
        "cpu.utilization": qsTr("Utilização da CPU"),
        "gpu.utilization": qsTr("Utilização da GPU"), "cpu.frequency": qsTr("Frequência da CPU"),
        "gpu.clock.sclk": qsTr("Frequência da GPU"), "gpu.clock.mclk": qsTr("Frequência da VRAM"),
        "cpu.temperature.package": qsTr("Temperatura média da CPU"),
        "cpu.temperature.package.max": qsTr("Temperatura máxima da CPU"), "gpu.temperature": qsTr("Temperatura média da GPU"),
        "gpu.temperature.max": qsTr("Temperatura máxima da GPU"), "gpu.temperature.junction": qsTr("Hotspot médio da GPU"),
        "gpu.temperature.junction.max": qsTr("Hotspot máximo da GPU"), "memory.used_bytes": qsTr("RAM usada"),
        "memory.used_ratio": qsTr("Ocupação da RAM"), "vram.used_bytes": qsTr("VRAM usada"), "vram.used_ratio": qsTr("Ocupação da VRAM"),
        "cpu.pressure.some.avg10": qsTr("Pressão da CPU"), "memory.pressure.some.avg10": qsTr("Pressão de memória"),
        "memory.swap_used_bytes": qsTr("Swap usado"), "memory.swap_ratio": qsTr("Ocupação de swap"),
        "storage.read_bytes_per_s": qsTr("Leitura"), "storage.write_bytes_per_s": qsTr("Escrita"),
        "storage.read_iops": qsTr("IOPS de leitura"), "storage.write_iops": qsTr("IOPS de escrita"),
        "storage.pressure.some.avg10": qsTr("PSI de armazenamento"),
        "time.above_16ms.ratio": qsTr("Fração acima de 16,67 ms"),
        "time.above_25ms.ratio": qsTr("Fração acima de 25 ms"),
        "time.above_33ms.ratio": qsTr("Fração acima de 33,33 ms"),
        "target.above.ratio": qsTr("Fração acima da meta"),
        "gpu.power.mean": qsTr("Potência média da GPU"),
        "gpu.power.max": qsTr("Potência máxima da GPU"), "gpu.energy": qsTr("Energia da GPU"),
        "gpu.presents_per_j": qsTr("Apresentações por joule"), "gpu.j_per_present": qsTr("Joules por apresentação"),
        "cpu.power.mean": qsTr("Potência média do pacote CPU"), "cpu.power.max": qsTr("Potência máxima do pacote CPU"),
        "cpu.energy": qsTr("Energia do pacote CPU")
    })
    readonly property var hints: ({
        "presentations": qsTr("Intervalos entre apresentações consecutivas válidas. A primeira apresentação do recorte não gera intervalo."),
        "time.above_16ms": qsTr("Limiar convencional de 16,67 ms. A meta de 60 FPS usa 1000/60 ms."),
        "target.within": qsTr("Percentual de intervalos com frametime ≤ 1000/meta."),
        "target.time_within": qsTr("Percentual do tempo observado nesses intervalos, ponderado pela duração de cada um."),
        "target.above": qsTr("Soma das durações dos intervalos acima de 1000/meta."),
        "gpu.energy": qsTr("Integração nos trechos com potência válida. Não é o consumo do sistema."),
        "gpu.presents_per_j": qsTr("Somente o trecho comum entre frametime e potência da GPU."),
        "coverage.energy": qsTr("Duração com potência válida em relação ao recorte.")
    })
    readonly property var fieldNames: ({
        distro: qsTr("Distribuição"), kernel: qsTr("Kernel"), cpu: "CPU", gpu: "GPU", driver: qsTr("Driver"),
        mesa: "Mesa", governor: "Governor", epp: "EPP", tuned: "Tuned", gamemode: qsTr("GameMode disponível"),
        application: qsTr("Aplicação associada"), proton_recorded: qsTr("Proton registrado"),
        gamemode_active: qsTr("GameMode ativo"), ram: "RAM", profile: qsTr("Perfil de coleta"),
        game: qsTr("Aplicação"), api: "API", proton: "Proton", resolution: qsTr("Resolução de saída"),
        internal_resolution: qsTr("Resolução interna"), preset: qsTr("Preset gráfico"), upscaler: "Upscaler",
        quality: qsTr("Qualidade do upscaler"), fg: "Frame Generation", fg_mul: qsTr("Multiplicador"),
        optiscaler: "OptiScaler", optiscaler_ver: qsTr("Versão do OptiScaler"), rt: "Ray Tracing",
        vsync: "VSync", fps_limit: qsTr("Limite de FPS"), scenario: qsTr("Cenário")
    })
    readonly property var chartModes: [
        {id:"frametime.ms", label:qsTr("Frametime"), x:qsTr("Tempo"), y:"ms", time:true, focusHi: 1000/30},
        {id:"fps.windowed", label:qsTr("FPS"), x:qsTr("Tempo"), y:"FPS", time:true, focusHi: 144},
        {id:"histogram", label:qsTr("Histograma"), x:qsTr("Frametime (ms)"), y:"%", categories:["<4","4–7","7–9","9–17","17–26","26–34","34–50","50–100","≥100"]},
        {id:"cdf", label:qsTr("Distribuição acumulada"), x:qsTr("Frametime (ms)"), y:"%"},
        {id:"percentiles", label:qsTr("Percentis"), x:qsTr("Percentil"), y:"ms", categories:["P50","P95","P99","P99,9"]},
        {id:"cpu.utilization", label:qsTr("CPU"), x:qsTr("Tempo"), y:"%", time:true},
        {id:"gpu.utilization", label:qsTr("GPU"), x:qsTr("Tempo"), y:"%", time:true},
        {id:"memory.used_bytes", label:qsTr("RAM"), x:qsTr("Tempo"), y:"B", time:true},
        {id:"vram.used_bytes", label:qsTr("VRAM"), x:qsTr("Tempo"), y:"B", time:true},
        {id:"cpu.temperature.package", label:qsTr("Temperatura da CPU"), x:qsTr("Tempo"), y:"°C", time:true},
        {id:"gpu.temperature", label:qsTr("Temperatura da GPU"), x:qsTr("Tempo"), y:"°C", time:true},
        {id:"gpu.power", label:qsTr("Potência da GPU"), x:qsTr("Tempo"), y:"W", time:true, focusHi: 0},
        {id:"cpu.power", label:qsTr("Potência da CPU"), x:qsTr("Tempo"), y:"W", time:true, focusHi: 0},
        {id:"storage.read_bytes_per_s", label:qsTr("Leitura"), x:qsTr("Tempo"), y:"B/s", time:true},
        {id:"efficiency", label:qsTr("Desempenho e energia"), x:qsTr("FPS no intervalo comum"), y:qsTr("apresentações/J")},
        {id:"deviations", label:qsTr("Cauda de frametime"), x:qsTr("Frametime menos orçamento (ms)"), y:"%"}
    ]
    function n(value, decimals) {
        return value === null || value === undefined || !isFinite(value) ? "—"
            : Number(value).toLocaleString(Qt.locale(), "f", decimals)
    }
    function amount(value, unit, delta) {
        if (value === null || value === undefined) return "—"
        let digits = unit === "" ? 0 : unit === "FPS" || unit === "1/s" || unit === "1/min" ? 1
            : unit === "1/J" || ((unit === "J" || unit === "J/apres.") && Math.abs(value) < 1) ? 3
            : unit === "%" || unit === "W" || unit === "°C" ? 1 : 2
        if (unit === "FPS" || unit === "1/s") unit = "FPS"
        let u = unit === "1/min" ? "/min" : unit === "1/J" ? qsTr("apres./J") : unit === "%" && delta ? "p.p." : unit
        if (unit === "B") { value /= 1073741824; u = "GiB"; digits = 1 }
        if (unit === "B/s") { value /= 1048576; u = "MiB/s"; digits = 1 }
        if (unit === "/s") { u = "IOPS"; digits = 0 }
        if (Math.abs(value) < .5 * Math.pow(10, -digits)) value = 0
        if (delta && value === 0) return ""
        return (delta && value > 0 ? "+" : "") + n(value, digits) + (u ? " " + u : "")
    }
    function relative(cell, unit) {
        if (cell === undefined || cell.relative === null || cell.relative === undefined) return ""
        return root.n(cell.relative, 1) + " %"
    }
    function rows(ids) {
        const all = model.metrics
        return ids.map(id => all.find(r => r.id === id)).filter(r => r !== undefined)
    }
    function cellOf(id, i) {
        const row = rows([id])[0]
        return row ? row.cells[i] : {}
    }
    function identity(entry) {
        if (!entry) return ""
        const parts = []
        if (entry.application) parts.push(entry.application)
        if (entry.name && entry.name !== entry.application) parts.push(entry.name)
        if (entry.date) parts.push(entry.date)
        return parts.join(" · ") || qsTr("Sem identificação")
    }
    function sessionTitle(entry) {
        if (!entry) return qsTr("Sem identificação")
        if (entry.name && entry.name !== entry.application) return entry.name
        return entry.application || entry.date || qsTr("Sem identificação")
    }
    function durationText(entry) {
        if (!entry || !entry.ready) return qsTr("Sem análise")
        return qsTr("Analisada %1 · observada %2")
            .arg(Format.duration(entry.duration))
            .arg(entry.observedSeconds ? Format.duration(entry.observedSeconds) : "—")
    }
    function plotted(p) {
        return p && p.v !== undefined && p.v !== null
    }
    function seriesHasValues(s) {
        const pts = s ? s.points : null
        if (!pts) return false
        for (let i = 0; i < pts.length; ++i) if (root.plotted(pts[i])) return true
        return false
    }
    function toggle(i) {
        let copy = Object.assign({}, hidden)
        copy[i] = !copy[i]; hidden = copy
    }
    function move(i, step) {
        let copy = Object.assign({}, hidden)
        copy[i] = hidden[i + step]; copy[i + step] = hidden[i]; hidden = copy
        model.move(i, step)
    }
    function remove(i) {
        let copy = {}
        for (let j = 0; j < entries.length - 1; ++j) copy[j] = hidden[j < i ? j : j + 1]
        hidden = copy
        model.remove(i)
    }

    component Caption: Text {
        color: Theme.textSecondary
        font.family: Theme.fontUi
        font.pixelSize: Theme.body
        elide: Text.ElideRight
    }
    component Heading: Text {
        color: Theme.text
        font.family: Theme.fontDisplay
        font.pixelSize: 24
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    component Pick: ComboBox {
        font.family: Theme.fontUi
        font.pixelSize: Theme.body
        palette.base: Theme.surface
        palette.button: Theme.surface
        palette.text: Theme.text
        palette.buttonText: Theme.text
        palette.highlight: Theme.accent
    }
    component Letter: Text {
        required property int position
        text: root.entries[position]?.label ?? ""
        color: root.colors[position] ?? Theme.text
        font.family: Theme.fontMono
        font.pixelSize: 17
        font.bold: true
    }
    component CutBar: Item {
        property real ratio: 0
        property color ink: Theme.accent
        implicitHeight: 8
        ShapeFrame { anchors.fill: parent; cut: 3; fill: Theme.hover; stroke: Theme.structure }
        Rectangle {
            visible: parent.ratio > 0
            x: 1; y: 1
            width: Math.max(0, (parent.width - 2) * Math.min(1, Math.max(0, parent.ratio)))
            height: parent.height - 2
            color: parent.ink
        }
    }
    component MetricTable: GeometricPanel {
        id: table
        required property var rows
        readonly property real tableWidth: labelWidth + 168 * Math.max(1, root.entries.length)
        Layout.fillWidth: false
        Layout.alignment: Qt.AlignLeft | Qt.AlignTop
        Layout.preferredWidth: tableWidth
        Layout.maximumWidth: tableWidth
        implicitWidth: tableWidth
        implicitHeight: bodyTable.implicitHeight + 2 * padding
        readonly property real labelWidth: 200
        ScrollView {
            anchors.fill: parent
            clip: true
            contentWidth: Math.max(availableWidth, table.labelWidth + 118 * root.entries.length)
            contentHeight: bodyTable.implicitHeight
            Column {
                id: bodyTable
                width: Math.max(table.body.width, table.labelWidth + 118 * root.entries.length)
                readonly property real cell: (width - table.labelWidth) / Math.max(1, root.entries.length)
                Row {
                    height: 72
                    Item { width: table.labelWidth; height: 1 }
                    Repeater {
                        model: root.entries
                        Column {
                            required property int index
                            required property var modelData
                            width: bodyTable.cell
                            Letter { position: parent.index; text: parent.modelData.label + (parent.index === root.model.reference ? " · REF" : "") }
                            Caption {
                                width: parent.width - 8
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                text: root.identity(parent.modelData)
                                ToolTip.visible: columnTip.hovered
                                ToolTip.text: root.identity(parent.modelData) + " · " + root.durationText(parent.modelData)
                                HoverHandler { id: columnTip }
                            }
                        }
                    }
                }
                Repeater {
                    model: table.rows
                    Rectangle {
                        id: metric
                        required property int index
                        required property var modelData
                        width: bodyTable.width
                        height: Math.max(52, label.implicitHeight + 12)
                        color: index % 2 ? Theme.hover : Theme.surface
                        Row {
                            anchors.fill: parent
                            Text {
                                id: label
                                width: table.labelWidth
                                height: parent.height
                                leftPadding: 6; rightPadding: 8
                                verticalAlignment: Text.AlignVCenter
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                text: root.names[metric.modelData.id] ?? ""
                                color: Theme.text
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.body
                                ToolTip.visible: hint.hovered && !!root.hints[metric.modelData.id]
                                ToolTip.text: root.hints[metric.modelData.id] ?? ""
                                HoverHandler { id: hint }
                            }
                            Repeater {
                                model: metric.modelData.cells
                                Column {
                                    id: cell
                                    required property int index
                                    required property var modelData
                                    width: bodyTable.cell
                                    topPadding: 6
                                    Text {
                                        width: parent.width - 8
                                        horizontalAlignment: Text.AlignRight
                                        font.family: Theme.fontMono
                                        font.pixelSize: Theme.body
                                        color: Theme.text
                                        text: root.amount(cell.modelData.value, metric.modelData.unit, false)
                                    }
                                    Text {
                                        width: parent.width - 8
                                        horizontalAlignment: Text.AlignRight
                                        font.family: Theme.fontMono
                                        font.pixelSize: 12
                                        color: Theme.textSecondary
                                        text: {
                                            if (cell.index === root.model.reference
                                                || cell.modelData.delta === null
                                                || cell.modelData.delta === undefined)
                                                return ""
                                            const d = root.amount(cell.modelData.delta, metric.modelData.unit, true)
                                            if (!d) return ""
                                            const rel = root.relative(cell.modelData, metric.modelData.unit)
                                            return d + (rel ? " · " + rel : "")
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Caption {
                    width: bodyTable.width
                    padding: 8
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    text: qsTr("Duração analisada: %1").arg(root.entries.map(e => e.label + " " + root.n(e.duration, 1) + " s").join(" · "))
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space8
        RowLayout {
            Layout.fillWidth: true
            Heading { text: qsTr("Comparação de desempenho"); font.pixelSize: Theme.pageTitle; Layout.fillWidth: true }
            GeometricButton { text: qsTr("Exportar"); enabled: !root.model.busy && root.entries.every(entry => entry.ready); onActivated: exportMenu.open() }
            GeometricButton { text: qsTr("Biblioteca"); onActivated: session.setOverlay("library") }
        }
        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            spacing: Theme.space4
            Repeater {
                model: [qsTr("Sessões"), qsTr("Visão geral"), qsTr("Desempenho"), qsTr("Gráficos"), qsTr("Ambiente")]
                GeometricButton {
                    required property int index
                    required property string modelData
                    text: modelData
                    compact: true
                    onActivated: root.tab = index
                    checked: root.tab === index
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.model.busy || root.model.notice.length > 0
            Caption {
                Layout.fillWidth: true
                text: root.model.busy ? qsTr("Analisando sessões…") : root.model.notice
            }
            GeometricButton { compact: true; text: qsTr("Cancelar"); visible: root.model.busy; onActivated: root.model.cancel() }
            GeometricButton { compact: true; text: qsTr("Recarregar"); visible: !root.model.busy; onActivated: root.model.reload() }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ScrollView {
                id: scroll
                anchors.fill: parent
                visible: root.tab !== 3
                contentWidth: availableWidth
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                Loader {
                    width: scroll.availableWidth
                    sourceComponent: root.tab === 0 ? sessionsPage : root.tab === 1 ? overviewPage
                                     : root.tab === 2 ? metricsPage : environmentPage
                    onLoaded: scroll.contentItem.contentY = 0
                }
            }
            Loader {
                anchors.fill: parent
                visible: root.tab === 3
                active: true
                sourceComponent: chartPage
            }
        }
    }

    Component {
        id: sessionsPage
        ColumnLayout {
            spacing: Theme.space8
            RowLayout {
                Layout.fillWidth: true
                Heading { Layout.fillWidth: true; text: qsTr("%1 sessões").arg(root.entries.length) }
                GeometricButton { text: qsTr("Adicionar sessão"); enabled: root.entries.length < 6; onActivated: addDialog.open() }
                GeometricButton { text: qsTr("Atualizar"); enabled: !root.model.busy; onActivated: root.model.reload() }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width >= 1060 ? 3 : width >= 690 ? 2 : 1
                rowSpacing: Theme.space8
                columnSpacing: Theme.space8
                Repeater {
                    model: root.entries
                    GeometricPanel {
                        id: entry
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 330
                        implicitHeight: entryBody.implicitHeight + 2 * padding
                        stroke: index === root.model.reference ? Theme.accent : Theme.structure
                        ColumnLayout {
                            id: entryBody
                            anchors.fill: parent
                            spacing: Theme.space4
                            RowLayout {
                                Layout.fillWidth: true
                                Letter { position: entry.index }
                                Heading {
                                    Layout.fillWidth: true
                                    text: root.sessionTitle(entry.modelData)
                                          + (entry.index === root.model.reference ? " · " + qsTr("Referência") : "")
                                }
                            }
                            Caption {
                                Layout.fillWidth: true
                                visible: !!entry.modelData.date && root.sessionTitle(entry.modelData) !== entry.modelData.date
                                text: entry.modelData.date
                            }
                            Caption { Layout.fillWidth: true; text: root.durationText(entry.modelData) }
                            Caption {
                                Layout.fillWidth: true
                                text: !entry.modelData.ready ? ""
                                      : entry.modelData.streamIndex < 0 ? qsTr("Sem frames")
                                        : (entry.modelData.streams[entry.modelData.streamIndex].label
                                           + (entry.modelData.streams[entry.modelData.streamIndex].state
                                              ? " · " + entry.modelData.streams[entry.modelData.streamIndex].state : ""))
                            }
                            Caption {
                                Layout.fillWidth: true
                                text: [entry.modelData.duplicate ? qsTr("Mesmo recorte de %1").arg(entry.modelData.duplicate) : "",
                                       entry.modelData.provisional ? qsTr("Provisória") : "",
                                       entry.modelData.quality === "partial" || entry.modelData.telemetryLimited || entry.modelData.multiTarget
                                           ? qsTr("Análise limitada") : ""].filter(Boolean).join(" · ")
                                visible: text.length > 0
                                ToolTip.visible: qualityTip.hovered && explanation.length > 0
                                ToolTip.text: explanation
                                readonly property string explanation: [
                                    entry.modelData.frameLimited ? qsTr("Leitura de frames limitada.") : "",
                                    entry.modelData.telemetryLimited ? qsTr("Leitura de telemetria limitada.") : "",
                                    entry.modelData.multiTarget ? qsTr("A fila contém múltiplas swapchains.") : ""
                                ].filter(Boolean).join(" ")
                                HoverHandler { id: qualityTip }
                            }
                            Item { Layout.fillWidth: true; Layout.fillHeight: true }
                            Flow {
                                Layout.fillWidth: true
                                Layout.preferredHeight: implicitHeight
                                Layout.fillHeight: false
                                spacing: Theme.space4
                                GeometricButton { compact: true; text: qsTr("Recorte"); enabled: !!entry.modelData.ready; onActivated: rangeDialog.edit(entry.index) }
                                GeometricButton { compact: true; text: qsTr("Referência"); visible: entry.index !== root.model.reference; onActivated: root.model.setReference(entry.index) }
                                GeometricButton { compact: true; text: "←"; Accessible.name: qsTr("Mover para antes"); enabled: entry.index > 0; onActivated: root.move(entry.index, -1) }
                                GeometricButton { compact: true; text: "→"; Accessible.name: qsTr("Mover para depois"); enabled: entry.index + 1 < root.entries.length; onActivated: root.move(entry.index, 1) }
                                GeometricButton { compact: true; text: qsTr("Remover"); enabled: root.entries.length > 2; onActivated: root.remove(entry.index) }
                            }
                        }
                    }
                }
            }
        }
    }
    Component {
        id: overviewPage
        ColumnLayout {
            spacing: Theme.space8
            RowLayout {
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Meta %1 FPS · %2 ms").arg(root.n(root.model.target, 0)).arg(root.n(1000 / root.model.target, 3))
                    ToolTip.visible: budgetTip.hovered
                    ToolTip.text: qsTr("Orçamento 1000/meta. O limiar 16,67 ms da tabela de estabilidade é convencional e distinto.")
                    HoverHandler { id: budgetTip }
                }
                Pick {
                    id: preset
                    model: ["30", "60", "90", "120", "144", qsTr("Personalizada")]
                    currentIndex: [30,60,90,120,144].includes(root.model.target) ? [30,60,90,120,144].indexOf(root.model.target) : 5
                    onActivated: if (currentIndex < 5) root.model.target = Number(currentText)
                }
                TextField {
                    visible: preset.currentIndex === 5
                    Layout.preferredWidth: 90
                    text: root.n(root.model.target, 0)
                    validator: IntValidator { bottom: 1; top: 10000 }
                    onEditingFinished: if (acceptableInput) root.model.target = Number.fromLocaleString(Qt.locale(), text)
                    Accessible.name: qsTr("Meta personalizada")
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: root.entries.length <= 3 || width >= 1180 ? Math.min(root.entries.length, 3) : 2
                rowSpacing: Theme.space8
                columnSpacing: Theme.space8
                Repeater {
                    model: root.entries
                    GeometricPanel {
                        id: card
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        implicitHeight: cardBody.implicitHeight + 2 * padding
                        stroke: index === root.model.reference ? Theme.accent : Theme.structure
                        ColumnLayout {
                            id: cardBody
                            anchors.fill: parent
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Letter { position: card.index }
                                Caption {
                                    Layout.fillWidth: true
                                    text: root.identity(card.modelData)
                                          + (card.index === root.model.reference ? " · " + qsTr("Referência") : "")
                                    wrapMode: Text.WordWrap
                                    elide: Text.ElideNone
                                }
                            }
                            Caption { text: root.durationText(card.modelData) }
                            Text {
                                Layout.fillWidth: true
                                text: root.amount(root.cellOf("fps.mean", card.index).value, "FPS", false)
                                color: root.colors[card.index]
                                font.family: Theme.fontDisplay
                                font.pixelSize: 36
                                font.weight: Font.DemiBold
                            }
                            Caption {
                                visible: card.index !== root.model.reference
                                text: {
                                    const c = root.cellOf("fps.mean", card.index)
                                    const abs = root.amount(c.delta, "FPS", true)
                                    const rel = abs ? root.relative(c, "FPS") : ""
                                    return !abs || abs === "—" ? "" : abs + (rel ? " · " + rel : "")
                                }
                            }
                            Repeater {
                                model: [
                                    {id: "fps.1pct_low", unit: "FPS"},
                                    {id: "frametime.p99", unit: "ms"},
                                    {id: "gpu.power.mean", unit: "W"}
                                ]
                                RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Caption { Layout.fillWidth: true; text: root.names[modelData.id] }
                                    Caption {
                                        font.family: Theme.fontMono
                                        color: Theme.text
                                        wrapMode: Text.WordWrap
                                        elide: Text.ElideNone
                                        horizontalAlignment: Text.AlignRight
                                        text: {
                                            const c = root.cellOf(modelData.id, card.index)
                                            const value = root.amount(c.value, modelData.unit, false)
                                            if (card.index === root.model.reference) return value
                                            const d = root.amount(c.delta, modelData.unit, true)
                                            const rel = d ? root.relative(c, modelData.unit) : ""
                                            return d && d !== "—" ? value + "  " + d + (rel ? " · " + rel : "") : value
                                        }
                                    }
                                }
                            }
                            Caption { text: qsTr("Intervalos na meta") }
                            CutBar {
                                Layout.fillWidth: true
                                ratio: { const v = root.cellOf("target.within", card.index).value; return v > 0 ? v / 100 : 0 }
                                ink: root.colors[card.index]
                            }
                            Caption { font.family: Theme.fontMono; color: Theme.text; text: root.amount(root.cellOf("target.within", card.index).value, "%", false) }
                            Caption { text: qsTr("Tempo na meta") }
                            CutBar {
                                Layout.fillWidth: true
                                ratio: { const v = root.cellOf("target.time_within", card.index).value; return v > 0 ? v / 100 : 0 }
                                ink: Theme.contrast
                            }
                            Caption { font.family: Theme.fontMono; color: Theme.text; text: root.amount(root.cellOf("target.time_within", card.index).value, "%", false) }
                            Caption {
                                Layout.fillWidth: true
                                text: qsTr("Cobertura temporal %1").arg(root.amount(root.cellOf("coverage", card.index).value, "%", false))
                            }
                            Caption {
                                visible: root.cellOf("gpu.presents_per_j", card.index).value != null
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                text: qsTr("%1 · cobertura energética %2")
                                      .arg(root.amount(root.cellOf("gpu.presents_per_j", card.index).value, "1/J", false))
                                      .arg(root.amount(root.cellOf("coverage.energy", card.index).value, "%", false))
                            }
                            Item { Layout.fillHeight: true }
                        }
                    }
                }
            }
            CollapsibleSection {
                title: qsTr("Limitações")
                Caption {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    text: qsTr("Diferenças contra a referência. Intervalos na meta: apresentações ≤ orçamento. Tempo na meta: duração desses intervalos. Uma execução não demonstra causalidade.")
                }
            }
        }
    }
    Component {
        id: metricsPage
        ColumnLayout {
            spacing: Theme.space12
            Repeater {
                model: root.groups
                CollapsibleSection {
                    id: group
                    required property var modelData
                    required property int index
                    title: modelData.name
                    expanded: index < 4
                    Loader {
                        Layout.fillWidth: true
                        active: group.expanded
                        sourceComponent: MetricTable { rows: root.rows(group.modelData.ids) }
                    }
                }
            }
        }
    }
    Component {
        id: chartPage
        ColumnLayout {
            id: charts
            anchors.fill: parent
            spacing: Theme.space8
            readonly property var mode: root.chartModes.find(m => m.id === root.chartId)
            readonly property var plotSeries: {
                const busy = root.model.busy
                const entries = root.entries
                void plotHost.width
                void root.viewStart
                void root.viewEnd
                return root.model.chart(root.chartId, root.normalized, Math.max(48, plotHost.width | 0),
                                        root.viewStart, root.viewEnd)
            }
            readonly property var visibleSeries: {
                const out = []
                const series = plotSeries || []
                for (let i = 0; i < series.length; ++i)
                    if (!root.hidden[i] && root.seriesHasValues(series[i])) out.push(series[i])
                return out
            }
            readonly property int hiddenWithData: {
                let n = 0
                const series = plotSeries || []
                for (let i = 0; i < series.length; ++i)
                    if (root.hidden[i] && root.seriesHasValues(series[i])) ++n
                return n
            }
            readonly property string emptyReason: {
                if (root.model.busy) return qsTr("Carregando gráfico")
                if (visibleSeries.length) return ""
                if (hiddenWithData) return qsTr("Nenhuma sessão visível")
                const list = root.entries || []
                let ready = false
                for (let i = 0; i < list.length; ++i) if (list[i].ready) ready = true
                if (!ready) return qsTr("Aguardando análise")
                return qsTr("Sem dados para este gráfico")
            }
            readonly property var dataBounds: {
                let min = Infinity, max = -Infinity, top = -Infinity, bottom = Infinity
                for (const s of visibleSeries) for (const p of s.points) if (root.plotted(p)) {
                    min = Math.min(min, p.t); max = Math.max(max, p.t)
                    bottom = Math.min(bottom, p.v); top = Math.max(top, p.v)
                }
                if (!isFinite(min)) return [0, 1, 0, 1]
                if (mode.time && root.normalized) { min = 0; max = 100 }
                else if (mode.time) min = Math.min(0, min)
                return [min, max > min ? max : min + 1, bottom, top > bottom ? top : bottom + 1]
            }
            readonly property var bounds: {
                let [lo, hi, bot, top] = dataBounds
                if (mode.time && !root.normalized && root.viewEnd > root.viewStart) {
                    lo = root.viewStart; hi = root.viewEnd
                }
                if (mode.y === "%") { bot = 0; top = 100 }
                else if (root.yMode === "manual") { bot = root.yManualLo; top = root.yManualHi }
                else if (root.yMode === "focus") {
                    bot = Math.min(0, bot)
                    const focus = mode.focusHi > 0 ? mode.focusHi : (top > 0 ? top * 0.65 : 1)
                    top = Math.max(focus, bot + 1)
                }
                return [lo, hi > lo ? hi : lo + 1, bot, top > bot ? top : bot + 1]
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: false
                spacing: Theme.space8
                Pick {
                    model: root.chartModes
                    textRole: "label"
                    currentIndex: root.chartModes.findIndex(m => m.id === root.chartId)
                    onActivated: { root.chartId = root.chartModes[currentIndex].id; root.viewStart = 0; root.viewEnd = 0 }
                }
                GeometricButton {
                    compact: true
                    text: root.separate ? qsTr("Separados") : qsTr("Sobrepostos")
                    checked: root.separate
                    onActivated: root.separate = !root.separate
                }
                GeometricButton {
                    compact: true
                    text: root.normalized ? qsTr("Tempo normalizado") : qsTr("Tempo relativo")
                    visible: charts.mode && charts.mode.time === true
                    checked: root.normalized
                    onActivated: root.normalized = !root.normalized
                    ToolTip.visible: timeTip.hovered && root.normalized
                    ToolTip.text: qsTr("Posições iguais não indicam o mesmo evento.")
                    HoverHandler { id: timeTip }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: false
                spacing: Theme.space8
                GeometricButton { compact: true; text: qsTr("Escala completa"); checked: root.yMode === "full"; onActivated: root.yMode = "full" }
                GeometricButton { compact: true; text: qsTr("Escala focada"); checked: root.yMode === "focus"; onActivated: root.yMode = "focus" }
                GeometricButton { compact: true; text: qsTr("Escala manual"); checked: root.yMode === "manual"; onActivated: root.yMode = "manual" }
                TextField {
                    visible: root.yMode === "manual"
                    Layout.preferredWidth: 72
                    text: root.n(root.yManualLo, 1)
                    onEditingFinished: root.yManualLo = Number.fromLocaleString(Qt.locale(), text)
                    Accessible.name: qsTr("Mínimo vertical")
                }
                TextField {
                    visible: root.yMode === "manual"
                    Layout.preferredWidth: 72
                    text: root.n(root.yManualHi, 1)
                    onEditingFinished: root.yManualHi = Number.fromLocaleString(Qt.locale(), text)
                    Accessible.name: qsTr("Máximo vertical")
                }
                Repeater {
                    model: charts.mode && charts.mode.y === "ms" && charts.mode.time ? [30,60,90,120,144] : []
                    GeometricButton {
                        required property int modelData
                        compact: true
                        text: modelData
                        checked: !!root.fpsGuides[modelData]
                        onActivated: {
                            let next = Object.assign({}, root.fpsGuides)
                            next[modelData] = !next[modelData]
                            root.fpsGuides = next
                        }
                    }
                }
                Item { Layout.fillWidth: true }
            }
            Flow {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                Layout.fillHeight: false
                spacing: Theme.space8
                Repeater {
                    model: root.entries
                    GeometricButton {
                        required property var modelData
                        required property int index
                        readonly property bool hasPoints: root.seriesHasValues(charts.plotSeries[index])
                        compact: true
                        text: modelData.label + " " + ["━","╍","┄","┅","┈","┉"][index] + " " + root.identity(modelData)
                        enabled: hasPoints
                        checked: enabled && !root.hidden[index]
                        foreground: checked ? root.colors[index] : Theme.textSecondary
                        onActivated: root.toggle(index)
                        Accessible.role: Accessible.CheckBox
                        Accessible.checked: checked
                    }
                }
            }
            Item {
                id: plotHost
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 160
                Caption {
                    anchors.centerIn: parent
                    visible: charts.emptyReason.length > 0
                    text: charts.emptyReason
                }
                Repeater {
                    model: charts.visibleSeries.length === 0 ? 0 : root.separate ? charts.visibleSeries.length : 1
                    GeometricPanel {
                        id: plot
                        required property int index
                        readonly property var values: root.separate ? [charts.visibleSeries[index]] : charts.visibleSeries
                        readonly property int count: root.separate ? charts.visibleSeries.length : 1
                        width: plotHost.width
                        height: root.separate
                            ? Math.max(120, (plotHost.height - Math.max(0, count - 1) * Theme.space8) / Math.max(1, count))
                            : plotHost.height
                        y: root.separate ? index * (height + Theme.space8) : 0
                        visible: charts.emptyReason.length === 0
                        Canvas {
                            id: canvas
                            anchors.fill: parent
                            property var values: plot.values
                            property var axes: charts.bounds
                            property var mode: charts.mode
                            property var guides: root.fpsGuides
                            property real cursorX: root.inspectX
                            property color ink: Theme.text
                            property color grid: Theme.structure
                            onValuesChanged: requestPaint()
                            onAxesChanged: requestPaint()
                            onModeChanged: requestPaint()
                            onGuidesChanged: requestPaint()
                            onCursorXChanged: requestPaint()
                            onInkChanged: requestPaint()
                            onWidthChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton
                                property real grabX: 0
                                property real grabLo: 0
                                property real grabHi: 0
                                onDoubleClicked: { root.viewStart = 0; root.viewEnd = 0; root.yMode = "focus" }
                                onPressed: mouse => {
                                    grabX = mouse.x; grabLo = charts.bounds[0]; grabHi = charts.bounds[1]
                                }
                                onPositionChanged: mouse => {
                                    const [lo, hi, bot, top] = canvas.axes
                                    const cats = canvas.mode.categories ?? []
                                    const x0 = 62, y0 = 26, w = width - x0 - 20, h = height - y0 - 44
                                    if (w <= 0 || h <= 0) return
                                    if (pressed && canvas.mode.time && !root.normalized && !cats.length) {
                                        const span = grabHi - grabLo
                                        const dx = (mouse.x - grabX) / w * span
                                        root.viewStart = grabLo - dx
                                        root.viewEnd = grabHi - dx
                                    }
                                    const x = cats.length ? Math.floor((mouse.x - x0) / w * cats.length) : lo + (mouse.x - x0) / w * (hi - lo)
                                    const y = top - (mouse.y - y0) / h * (top - bot)
                                    root.inspectX = x
                                    root.inspectY = y
                                }
                                onExited: { root.inspectX = Number.NaN; root.inspectY = Number.NaN }
                                onWheel: wheel => {
                                    if (!canvas.mode.time || root.normalized) return
                                    const [lo, hi] = canvas.axes
                                    const x0 = 62, w = width - 82
                                    const at = lo + (wheel.x - x0) / Math.max(1, w) * (hi - lo)
                                    const factor = wheel.angleDelta.y > 0 ? 0.8 : 1.25
                                    const span = Math.max(0.2, (hi - lo) * factor)
                                    root.viewStart = at - span * (at - lo) / (hi - lo)
                                    root.viewEnd = root.viewStart + span
                                    wheel.accepted = true
                                }
                            }
                            onPaint: {
                                let c = getContext("2d"); c.reset()
                                let x0 = 62, y0 = 26, w = width - x0 - 20, h = height - y0 - 44
                                if (w <= 0 || h <= 0) return
                                let [lo, hi, bot, top] = axes
                                let cats = mode.categories ?? []
                                let xpos = x => x0 + (cats.length ? (x + .5) / cats.length : (x - lo) / (hi - lo)) * w
                                let ypos = y => y0 + h - (y - bot) * h / (top - bot)
                                c.font = "13px '" + Theme.fontMono + "'"
                                c.fillStyle = ink; c.strokeStyle = grid
                                const series = []
                                const raw = values
                                if (raw && raw.label !== undefined) series.push(raw)
                                else if (raw) for (let i = 0; i < raw.length; ++i) if (raw[i] && raw[i].label !== undefined) series.push(raw[i])
                                c.fillText(mode.y + (root.separate && series.length ? " · " + series[0].label : ""), 2, 15)
                                for (let j = 0; j <= 4; ++j) {
                                    let v = bot + (top - bot) * j / 4, y = ypos(v)
                                    c.beginPath(); c.moveTo(x0, y); c.lineTo(x0 + w, y); c.stroke()
                                    c.fillText(root.n(v, Math.abs(top - bot) < 3 ? 2 : 0), 2, y + 4)
                                }
                                if (mode.y === "ms" && mode.time) {
                                    c.setLineDash([4, 4])
                                    for (const fps of [30, 60, 90, 120, 144]) {
                                        if (!guides[fps]) continue
                                        const ms = 1000 / fps
                                        c.strokeStyle = Theme.warning
                                        c.beginPath(); c.moveTo(x0, ypos(ms)); c.lineTo(x0 + w, ypos(ms)); c.stroke()
                                        c.fillStyle = Theme.warning
                                        c.fillText(fps + " FPS", x0 + w - 52, ypos(ms) - 4)
                                    }
                                    c.setLineDash([])
                                }
                                c.fillStyle = ink; c.strokeStyle = grid; c.textAlign = "center"
                                for (let j = 0; j < (cats.length || 5); ++j) {
                                    if (cats.length > 5 && w < 480 && j % 2) continue
                                    let v = cats.length ? j : lo + (hi - lo) * j / 4
                                    let tick = cats.length ? cats[j]
                                        : mode.time && !root.normalized && hi - lo >= 90 ? Format.duration(v)
                                        : root.n(v, Math.abs(hi - lo) < 20 ? 1 : 0)
                                    c.fillText(tick, xpos(v), y0 + h + 16)
                                }
                                c.fillText(mode.time && root.normalized ? qsTr("Tempo normalizado (%)") : mode.x, x0 + w/2, height - 6)
                                c.save(); c.beginPath(); c.rect(x0 - 4, y0 - 5, w + 8, h + 6); c.clip()
                                let clipped = false
                                for (let j = 0; j < series.length; ++j) {
                                    let s = series[j], slot = Math.max(0, String(s.label).charCodeAt(0) - 65)
                                    c.strokeStyle = root.colors[slot]; c.fillStyle = root.colors[slot]; c.lineWidth = 2
                                    c.setLineDash([])
                                    c.globalAlpha = 0.22
                                    for (const p of s.points) {
                                        if (!root.plotted(p) || p.lo === undefined || p.hi === undefined) continue
                                        const x = xpos(p.t)
                                        const yHi = ypos(Math.min(top, Math.max(bot, p.hi)))
                                        const yLo = ypos(Math.min(top, Math.max(bot, p.lo)))
                                        c.fillRect(x - 1, yHi, 2, Math.max(1, yLo - yHi))
                                    }
                                    c.globalAlpha = 1
                                    c.setLineDash(root.patterns[slot])
                                    let connected = false, endX = Number.NaN
                                    c.beginPath()
                                    for (const p of s.points) {
                                        if (!root.plotted(p)) { connected = false; continue }
                                        const x = xpos(p.t)
                                        endX = x
                                        if (p.max !== undefined && (p.max > top || p.min < bot)) clipped = true
                                        if (p.v > top || p.v < bot) {
                                            clipped = true
                                            const y = ypos(Math.min(top, Math.max(bot, p.v)))
                                            c.fillRect(x - 2, y - 2, 4, 4)
                                            connected = false
                                            continue
                                        }
                                        const y = ypos(p.v)
                                        if (cats.length) {
                                            const band = w / cats.length * .78, bw = band / series.length
                                            c.fillRect(x - band/2 + j * bw, y, Math.max(1, bw - 2), ypos(0) - y)
                                        } else if (mode.id === "efficiency" || s.points.length === 1) {
                                            c.fillRect(x - 3, y - 3, 6, 6)
                                        } else {
                                            if (p.min !== undefined && p.max !== undefined && p.max !== p.min) {
                                                c.fillRect(x - 0.5, ypos(Math.min(top, p.max)), 1,
                                                           Math.max(1, ypos(Math.max(bot, p.min)) - ypos(Math.min(top, p.max))))
                                            }
                                            if (connected) c.lineTo(x, y)
                                            else {
                                                c.moveTo(x, y)
                                                c.fillRect(x - 1, y - 1, 2, 2)
                                            }
                                            connected = true
                                        }
                                    }
                                    c.stroke()
                                    if (!cats.length && s.points.length > 1 && isFinite(endX)) {
                                        c.setLineDash([2, 3])
                                        c.beginPath(); c.moveTo(endX, y0); c.lineTo(endX, y0 + h); c.stroke()
                                        c.setLineDash(root.patterns[slot])
                                        c.fillText(s.label, endX, y0 + 12)
                                    }
                                }
                                if (!isNaN(root.inspectX) && !cats.length) {
                                    c.setLineDash([])
                                    c.strokeStyle = Theme.contrast
                                    c.beginPath(); c.moveTo(xpos(root.inspectX), y0); c.lineTo(xpos(root.inspectX), y0 + h); c.stroke()
                                }
                                c.restore()
                                if (clipped && root.yMode !== "full") {
                                    c.textAlign = "left"
                                    c.fillStyle = Theme.warning
                                    c.fillText(qsTr("Valores fora da escala"), x0, y0 + 12)
                                }
                            }
                        }
                    }
                }
            }
            Caption {
                visible: {
                    const list = root.entries || []
                    for (let i = 0; i < list.length; ++i)
                        if (list[i].seriesReduced && root.chartId.indexOf("fps") === 0) return true
                    return false
                }
                Layout.fillWidth: true
                text: qsTr("FPS por janela: série reduzida.")
            }
            Caption {
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.preferredHeight: implicitHeight
                font.family: Theme.fontMono
                text: isNaN(root.inspectX) ? " " : qsTr("Cursor: %1 · %2 %3")
                      .arg(charts.mode && charts.mode.time && !root.normalized
                           ? Format.duration(root.inspectX) : root.n(root.inspectX, 2))
                      .arg(root.n(root.inspectY, 2)).arg(charts.mode ? charts.mode.y : "")
            }
        }
    }

    Component {
        id: environmentPage
        ColumnLayout {
            id: env
            property bool showSame: false
            property bool showUnknown: false
            spacing: Theme.space8
            Flow {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                spacing: Theme.space8
                GeometricButton { compact: true; text: qsTr("Campos iguais"); checked: env.showSame; onActivated: env.showSame = !env.showSame }
                GeometricButton { compact: true; text: qsTr("Campos desconhecidos"); checked: env.showUnknown; onActivated: env.showUnknown = !env.showUnknown }
            }
            Repeater {
                model: [false, true]
                ColumnLayout {
                    id: origin
                    required property bool modelData
                    Layout.fillWidth: true
                    Heading { text: origin.modelData ? qsTr("Configuração declarada") : qsTr("Ambiente registrado") }
                    readonly property var fields: root.model.environment.filter(f => {
                        if (f.declared !== modelData) return false
                        const different = f.statuses.some(s => s === "different")
                        if (different) return true
                        if (env.showSame && f.known && f.same) return true
                        if (env.showUnknown && f.statuses.some(s => s === "unknown")) return true
                        return false
                    })
                    Caption { visible: origin.fields.length === 0; text: qsTr("Sem diferenças exibidas") }
                    GeometricPanel {
                        visible: origin.fields.length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: matrix.implicitHeight + 2 * padding
                        Column {
                            id: matrix
                            width: parent.width
                            Row {
                                height: 28
                                Caption { width: Math.min(200, matrix.width * 0.28); text: "" }
                                Repeater {
                                    model: root.entries
                                    Letter { required property int index; position: index; width: (matrix.width - Math.min(200, matrix.width * 0.28)) / Math.max(1, root.entries.length) }
                                }
                            }
                            Repeater {
                                model: origin.fields
                                Rectangle {
                                    id: envRow
                                    required property var modelData
                                    width: matrix.width
                                    height: 36
                                    color: {
                                        const hasDiff = modelData.statuses.some(s => s === "different")
                                        return hasDiff ? Theme.hover : Theme.surface
                                    }
                                    Row {
                                        anchors.fill: parent
                                        Caption {
                                            width: Math.min(200, matrix.width * 0.28)
                                            height: parent.height
                                            leftPadding: 6
                                            verticalAlignment: Text.AlignVCenter
                                            color: Theme.text
                                            text: root.fieldNames[envRow.modelData.id] ?? envRow.modelData.id
                                        }
                                        Repeater {
                                            model: envRow.modelData.values
                                            Caption {
                                                required property int index
                                                required property var modelData
                                                width: (matrix.width - Math.min(200, matrix.width * 0.28)) / Math.max(1, root.entries.length)
                                                height: parent.height
                                                verticalAlignment: Text.AlignVCenter
                                                color: envRow.modelData.statuses[index] === "different" ? Theme.accent
                                                       : envRow.modelData.statuses[index] === "unknown" ? Theme.textSecondary
                                                       : Theme.text
                                                text: modelData || "—"
                                                font.italic: !modelData
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: rangeDialog
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 465)
        title: qsTr("Editar recorte")
        modal: true
        standardButtons: Dialog.Apply | Dialog.Cancel
        property int row: -1
        function edit(i) {
            row = i
            const s = root.entries[i]
            stream.model = (s.streams || []).map(x => x.label + (x.state ? " · " + x.state : ""))
            stream.currentIndex = s.streamIndex
            const sw = (s.streams && s.streams[s.streamIndex] && s.streams[s.streamIndex].swapchains) || []
            swapchain.model = sw.map(x => x.label)
            swapchain.currentIndex = s.swapchainIndex >= 0 ? s.swapchainIndex : -1
            start.text = root.n(s.from, 3)
            end.text = s.to ? root.n(s.to, 3) : ""
            open()
        }
        onApplied: {
            const parse = t => {
                if (!t.length) return 0
                try { return Number.fromLocaleString(Qt.locale(), t) } catch (_) { return NaN }
            }
            root.model.setRange(row, stream.currentIndex, parse(start.text), parse(end.text), swapchain.currentIndex)
            close()
        }
        ColumnLayout {
            width: parent.width
            Pick {
                id: stream
                Layout.fillWidth: true
                visible: count > 1
                Accessible.name: qsTr("Processo")
                onActivated: {
                    const s = root.entries[rangeDialog.row]
                    const item = s && s.streams ? s.streams[currentIndex] : null
                    const sw = (item && item.swapchains) || []
                    swapchain.model = sw.map(x => x.label)
                    swapchain.currentIndex = sw.length > 1 ? 0 : -1
                }
            }
            Pick {
                id: swapchain
                Layout.fillWidth: true
                visible: count > 1
                Accessible.name: qsTr("Swapchain")
            }
            Caption { text: qsTr("Início (s)") }
            TextField { id: start; Layout.fillWidth: true; validator: DoubleValidator { bottom: 0 } Accessible.name: qsTr("Início (s)") }
            Caption { text: qsTr("Fim (s)") }
            TextField { id: end; Layout.fillWidth: true; placeholderText: qsTr("Até o fim"); validator: DoubleValidator { bottom: 0 } Accessible.name: qsTr("Fim (s)") }
            Caption {
                Layout.fillWidth: true
                visible: root.entries[rangeDialog.row]?.streamTime ?? false
                text: qsTr("Tempo relativo ao início do fluxo.")
            }
        }
    }
    Dialog {
        id: addDialog
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 620)
        title: qsTr("Adicionar sessão")
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: if (candidate.currentIndex >= 0) root.model.add(candidate.currentValue)
        Pick { id: candidate; width: parent.width; model: root.model.choices; textRole: "choice"; valueRole: "id" }
    }
    Menu {
        id: exportMenu
        x: root.width - width - Theme.space24
        y: 62
        MenuItem { text: "CSV"; onTriggered: output.choose(true) }
        MenuItem { text: "JSON"; onTriggered: output.choose(false) }
    }
    FileDialog {
        id: output
        property bool csv: false
        function choose(asCsv) {
            csv = asCsv
            nameFilters = csv ? ["CSV (*.csv)"] : ["JSON (*.json)"]
            defaultSuffix = csv ? "csv" : "json"
            open()
        }
        title: qsTr("Exportar comparação")
        fileMode: FileDialog.SaveFile
        onAccepted: root.model.exportTo(selectedFile, csv)
    }
}
