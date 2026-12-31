import QtQuick
import QtQuick.Shapes
import PerfLens
import "KaleidoscopeGeometry.js" as Geo

Item {
    id: scene
    property int currentPanel: 0
    property real heroSize: Geo.board
    property real scrollOffset: 0
    property bool inputEnabled: true
    readonly property real railWidth: Geo.railWidth
    readonly property real overviewScale: heroSize / Geo.board
    readonly property real dockFit: Math.min(1, (height - 10) / Geo.dockHeight)
    property real progress: currentPanel === 0 ? 0 : 1
    readonly property real panelReveal: Math.max(0, Math.min(1, (progress - 0.68) / 0.32))
    signal selected(int slot)
    signal returnToInstrument()

    Behavior on progress {
        enabled: !Theme.reduceMotion
        NumberAnimation { duration: 560; easing.type: Easing.InOutCubic }
    }

    function activate(slot) {
        if (slot === 0)
            returnToInstrument()
        selected(slot)
    }

    function focusSlot(slot, reason) {
        const tile = fragments.itemAt(slot)
        if (tile)
            tile.forceActiveFocus(reason)
    }

    function moveFocus(slot, dx, dy) {
        const origin = fragments.itemAt(slot)
        let best = -1
        let distance = Infinity
        for (let i = 0; i < fragments.count; ++i) {
            const target = fragments.itemAt(i)
            const x = target.x - origin.x
            const y = target.y - origin.y
            const along = x * dx + y * dy
            if (along <= 0.01)
                continue
            const across = x * dy - y * dx
            const score = along + 2 * across * across / along
            if (score < distance) {
                best = i
                distance = score
            }
        }
        if (best >= 0)
            focusSlot(best, Qt.TabFocusReason)
    }

    function statusLabel(status) {
        switch (status) {
        case "stale": return I18n.stale
        case "unsupported": return I18n.unsupported
        case "permission-denied": return I18n.permissionDenied
        default: return I18n.unavailable
        }
    }

    function metric(id) {
        return telemetry.metrics[id] || { status: "unavailable", reason: I18n.waitingSample }
    }

    function number(value, digits) {
        return Number(value).toLocaleString(Qt.locale(), "f", digits)
    }

    function rate(sample) {
        let value = sample.value
        const units = ["B/s", "KiB/s", "MiB/s", "GiB/s", "TiB/s"]
        let i = 0
        while (value >= 1024 && i < units.length - 1) {
            value /= 1024
            ++i
        }
        return { value: number(value, i === 0 || value >= 100 ? 0 : 1), unit: units[i] }
    }

    function reading(sample, convert) {
        if (!sample.available)
            return { value: "—", unit: "" }
        if (convert)
            return rate(sample)
        if (sample.unit === "MHz")
            return { value: number(sample.value / 1000, 2), unit: "GHz" }
        return { value: String(sample.display), unit: sample.unit || "" }
    }

    function summary(title, main, secondaryPrefix, second, isRate) {
        const a = reading(main, isRate)
        const b = reading(second, isRate)
        return {
            title: title, value: a.value, unit: a.unit, status: main.status,
            detail: main.available && second.available ? secondaryPrefix + b.value + " " + b.unit
                                                       : statusLabel(main.available ? second.status : main.status),
            reason: [main.available ? "" : main.reason, second.available ? "" : second.reason]
                    .filter((text, i, all) => text && all.indexOf(text) === i).join(" · ")
        }
    }

    function dataFor(slot) {
        switch (slot) {
        case 0:
            return {
                title: "PerfLens", value: telemetry.demonstration ? I18n.originDemo
                                           : telemetry.collectionPaused ? I18n.collectionPaused
                                           : telemetry.collectionState === "live" ? I18n.live : qsTr("Iniciando"),
                detail: "", status: "available", unit: "", reason: ""
            }
        case 1:
            return summary(I18n.processor, metric("cpu.utilization"), "", metric("cpu.frequency"), false)
        case 2:
            return summary(I18n.gpu, metric("gpu.utilization"), "", metric("gpu.temperature"), false)
        case 3:
            return summary(I18n.memory, metric("memory.used_ratio"), "", metric("memory.used_bytes"), false)
        case 4:
            return summary(I18n.storage, metric("storage.read_bytes_per_s"),
                           "E ", metric("storage.write_bytes_per_s"), true)
        case 5:
            return summary(I18n.network, metric("network.rx_bytes_per_s"),
                           "↑ ", metric("network.tx_bytes_per_s"), true)
        case 6: {
            const ready = telemetry.collectionState === "live" || telemetry.demonstration
            return { title: I18n.processes, value: ready ? String(processModel.count) : "—",
                     unit: "", detail: ready ? "" : I18n.unavailable,
                     status: ready ? "available" : "unavailable", reason: "" }
        }
        case 7: {
            const sensors = telemetry.sensors
            const ready = sensors.length > 0
            const count = ready ? sensors.filter(sensor => sensor.available).length : 0
            return { title: I18n.sensors, value: ready ? String(count) : "—", unit: "",
                     detail: "", status: ready ? "available" : "unavailable",
                     reason: ready ? "" : I18n.emptySensors }
        }
        default: {
            const distro = telemetry.distribution.split("(")[0].trim().replace(/\sLinux(?=\s+\d)/, "")
            return { title: I18n.system, value: telemetry.architecture || "—", unit: "",
                     detail: distro || I18n.unavailable,
                     status: telemetry.architecture ? "available" : "unavailable",
                     reason: telemetry.distribution || "" }
        }
        }
    }

    Shape {
        x: scene.width / 2 - Geo.half
        y: scene.heroSize / 2 + 12 - scene.scrollOffset - Geo.half
        width: Geo.tileBox
        height: Geo.tileBox
        scale: scene.overviewScale
        opacity: Math.max(0, 1 - scene.progress * 3)
        visible: opacity > 0
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.structure
            strokeWidth: 1
            PathPolyline {
                path: {
                    const edge = Geo.shifted(Geo.outline(8), Geo.half, Geo.half)
                    return edge.concat([edge[0]])
                }
            }
        }
    }

    Repeater {
        id: fragments
        model: 9
        KaleidoscopeFragment {
            required property int index
            readonly property var part: Geo.parts[index]
            readonly property var dock: Geo.dock[index]
            readonly property var payload: scene.dataFor(index)
            readonly property real split: Math.sin(scene.progress * Math.PI)
            slot: index
            flow: index === 4 || index === 5
            vertices: part.vertices
            title: payload.title
            value: payload.value
            unit: payload.unit
            detail: payload.detail
            status: payload.status || "unavailable"
            description: payload.reason || ""
            selected: scene.currentPanel === index
            z: emphasized ? 3 : selected ? 2 : index === 0 ? 1 : 0
            enabled: scene.inputEnabled
            scale: scene.overviewScale * (1 - scene.progress) + dock.scale * scene.dockFit * scene.progress
            x: (scene.width / 2 + part.point.x * scene.overviewScale) * (1 - scene.progress)
               + (scene.railWidth / 2 + (dock.x - scene.railWidth / 2) * scene.dockFit) * scene.progress
               - Geo.half + part.point.x * split * 0.075
            y: (scene.heroSize / 2 + 12 - scene.scrollOffset + part.point.y * scene.overviewScale)
               * (1 - scene.progress) + dock.y * scene.dockFit * scene.progress
               - Geo.half + part.point.y * split * 0.075
            angle: split * (index % 2 === 0 ? 4 : -4)
            opacity: selected ? 1 : 1 - split * 0.12
            onActivated: scene.activate(index)
            onDirectionRequested: (dx, dy) => scene.moveFocus(index, dx, dy)
        }
    }
}
