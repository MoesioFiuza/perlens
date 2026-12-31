import QtQuick
import PerfLens

Item {
    id: root
    clip: false
    property int currentPanel: 0
    property int highlightSlot: 0
    signal selected(int index)

    readonly property bool expanded: currentPanel === 0
    property real morph: expanded ? 1 : 0
    readonly property bool compact: morph < 0.38
    readonly property int compactHeight: geo.compactHeight()
    readonly property int compactWidth: geo.compactRail

    Behavior on morph {
        NumberAnimation {
            duration: Theme.motionRebuild
            easing.type: Easing.InOutCubic
        }
    }

    GeometryLayout { id: geo }

    readonly property var titles: [
        I18n.processor, I18n.gpu, I18n.memory, I18n.storage,
        I18n.network, I18n.processes, I18n.sensors, I18n.system
    ]
    readonly property var labels: ["02", "03", "04", "05", "06", "07", "08", "09"]

    readonly property var pack: {
        const _m = root.morph
        const _w = root.width
        const _h = root.height
        const _sel = root.currentPanel
        const over = geo.overview(_w, _h)
        const focus = geo.focused(_w, _h, _sel)
        const out = []
        for (let i = 0; i < 9; ++i) {
            const mixed = geo.mix(focus[i], over[i], _m, i)
            mixed.kind = over[i].kind
            out.push(mixed)
        }
        return out
    }

    function metric(id) {
        return telemetry.metrics[id] || {
            display: "—",
            unit: "",
            available: false,
            reason: "Ausente no snapshot",
            status: "unavailable"
        }
    }

    function storagePrimary() {
        const list = telemetry.storage
        let cap = 0
        let used = 0
        for (let i = 0; i < list.length; ++i) {
            if (list[i].available && list[i].capacity > 0) {
                cap += list[i].capacity
                used += list[i].used
            }
        }
        if (cap > 0) {
            return {
                display: (100.0 * used / cap).toLocaleString(Qt.locale(), "f", 1),
                unit: "%",
                available: true,
                reason: "",
                status: "available",
                secondary: "ocupação dos volumes locais"
            }
        }
        const read = metric("storage.read_bytes_per_s")
        return {
            display: read.display,
            unit: read.unit,
            available: !!read.available,
            reason: read.reason || "Atividade não disponível",
            status: read.status || "unavailable",
            secondary: read.available ? ("escrita " + metric("storage.write_bytes_per_s").display + " " + metric("storage.write_bytes_per_s").unit) : ""
        }
    }

    function tileData(slot) {
        switch (slot) {
        case 1: {
            const util = metric("cpu.utilization")
            const freq = metric("cpu.frequency")
            return {
                primary: util.display,
                unit: util.unit,
                available: !!util.available,
                status: util.status || "unavailable",
                reason: util.reason || "",
                secondary: freq.available ? (freq.display + " " + freq.unit) : (freq.reason || "")
            }
        }
        case 2: {
            const util = metric("gpu.utilization")
            const temp = metric("gpu.temperature")
            return {
                primary: util.display,
                unit: util.unit,
                available: !!util.available,
                status: util.status || "unavailable",
                reason: util.reason || "",
                secondary: temp.available ? (temp.display + " " + temp.unit) : (temp.reason || "")
            }
        }
        case 3: {
            const ratio = metric("memory.used_ratio")
            const used = metric("memory.used_bytes")
            return {
                primary: ratio.display,
                unit: ratio.unit,
                available: !!ratio.available,
                status: ratio.status || "unavailable",
                reason: ratio.reason || "",
                secondary: used.available ? (used.display + " " + used.unit) : (used.reason || "")
            }
        }
        case 4:
            return storagePrimary()
        case 5: {
            const rx = metric("network.rx_bytes_per_s")
            const tx = metric("network.tx_bytes_per_s")
            return {
                primary: rx.display,
                unit: rx.unit,
                available: !!rx.available,
                status: rx.status || "unavailable",
                reason: rx.reason || "",
                secondary: tx.available ? ("↑ " + tx.display + " " + tx.unit) : (tx.reason || "")
            }
        }
        case 6: {
            const n = processModel.count
            return {
                primary: String(n),
                unit: "",
                available: true,
                status: "available",
                reason: "",
                secondary: ""
            }
        }
        case 7: {
            const n = telemetry.sensors.length
            let ready = 0
            for (let i = 0; i < n; ++i) {
                if (telemetry.sensors[i].available)
                    ++ready
            }
            return {
                primary: String(n),
                unit: "",
                available: n > 0,
                status: n > 0 ? "available" : "unavailable",
                reason: n > 0 ? "" : "Nenhum sensor hwmon visível",
                secondary: n > 0 ? (ready + " com leitura") : ""
            }
        }
        case 8:
            return {
                primary: telemetry.architecture.length ? telemetry.architecture : "—",
                unit: "",
                available: telemetry.hostname.length > 0,
                status: telemetry.hostname.length > 0 ? "available" : "unavailable",
                reason: telemetry.hostname.length > 0 ? "" : "Identidade incompleta",
                secondary: telemetry.distribution
            }
        default:
            return { primary: "—", unit: "", available: false, status: "unavailable", reason: "", secondary: "" }
        }
    }

    function activate(slot) {
        root.highlightSlot = slot
        root.selected(slot)
    }

    function neighbor(slot) {
        if (slot <= 0 || slot > 8)
            return []
        const prev = slot === 1 ? 8 : slot - 1
        const next = slot === 8 ? 1 : slot + 1
        return [prev, next]
    }

    property int hoveredSlot: -1

    function nudgeFor(slot) {
        if (hoveredSlot < 0)
            return Qt.point(0, 0)
        if (slot === hoveredSlot)
            return Qt.point(0, 0)
        const adj = neighbor(hoveredSlot)
        if (slot === adj[0] || slot === adj[1])
            return Qt.point(slot < hoveredSlot ? -2 : 2, 0)
        return Qt.point(0, 0)
    }

    StructuralLines {
        id: lines
        anchors.fill: parent
        lineOpacity: 0.22 + root.morph * 0.28
        leftEdge: Math.min(pack[0].x, pack[1].x, pack[3].x, pack[5].x) - 4
        topEdge: Math.min(pack[0].y, pack[1].y, pack[2].y) - 4
        rightEdge: Math.max(pack[0].x + pack[0].w, pack[2].x + pack[2].w, pack[4].x + pack[4].w, pack[8].x + pack[8].w) + 4
        bottomEdge: Math.max(pack[5].y + pack[5].h, pack[6].y + pack[6].h, pack[7].y + pack[7].h, pack[8].y + pack[8].h) + 4
        coreX: pack[0].x
        coreY: pack[0].y
        coreW: pack[0].w
        coreH: pack[0].h
    }

    NavigationCore {
        id: core
        x: pack[0].x
        y: pack[0].y
        width: pack[0].w
        height: pack[0].h
        kind: pack[0].kind
        tileRotation: pack[0].rot
        selected: root.currentPanel === 0
        highlighted: root.highlightSlot === 0
        compact: root.compact
        z: 3
        onActivated: root.activate(0)
        onHoverChanged: function (slot, hovering) {
            root.hoveredSlot = hovering ? slot : -1
            if (hovering)
                root.highlightSlot = 0
        }
    }

    Repeater {
        id: tiles
        model: 8
        NavigationTile {
            readonly property var payload: root.tileData(index + 1)
            slot: index + 1
            indexLabel: root.labels[index]
            title: root.titles[index]
            x: pack[index + 1].x
            y: pack[index + 1].y
            width: pack[index + 1].w
            height: pack[index + 1].h
            kind: pack[index + 1].kind
            tileRotation: pack[index + 1].rot
            compact: root.compact
            selected: root.currentPanel === index + 1
            highlighted: root.highlightSlot === index + 1
            nudgeX: root.nudgeFor(index + 1).x
            nudgeY: root.nudgeFor(index + 1).y
            z: selected || highlighted ? 4 : 2
            primary: payload && payload.primary !== undefined ? payload.primary : "—"
            primaryUnit: payload && payload.unit ? payload.unit : ""
            secondary: payload && payload.secondary ? payload.secondary : ""
            available: !!(payload && payload.available)
            status: payload && payload.status ? payload.status : "unavailable"
            reason: payload && payload.reason ? payload.reason : ""
            onActivated: root.activate(index + 1)
            onHoverChanged: function (slot, hovering) {
                root.hoveredSlot = hovering ? slot : -1
                if (hovering)
                    root.highlightSlot = slot
            }
        }
    }

    focus: true
    Keys.onPressed: function (event) {
        if (event.key === Qt.Key_Escape) {
            activate(0)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Left) {
            highlightSlot = highlightSlot <= 1 ? 8 : highlightSlot - 1
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Right) {
            highlightSlot = highlightSlot >= 8 ? 1 : highlightSlot + 1
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Up) {
            highlightSlot = 0
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Down) {
            if (highlightSlot === 0)
                highlightSlot = 1
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            activate(highlightSlot)
            event.accepted = true
        }
    }
}
