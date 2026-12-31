.pragma library

function number(value, digits = 1) {
    if (value === undefined || value === null || value === "" || !Number.isFinite(Number(value)))
        return "—"
    return Number(value).toLocaleString(Qt.locale(), "f", digits)
}

function measure(value, unit, digits = 1) {
    const text = number(value, digits)
    return text === "—" || !unit ? text : text + " " + unit
}

function percent(ratio, digits = 1) {
    return measure(ratio === null || ratio === undefined || ratio === "" ? undefined : ratio * 100, "%", digits)
}

function metricName(id, fallback) {
    const names = {
        "fps.mean": qsTr("FPS médio"), "fps.1pct_low": qsTr("1% Low"),
        "fps.0.1pct_low": qsTr("0,1% Low"), "frametime.ms": qsTr("Frametime"),
        "frametime.mean": qsTr("Frametime médio"), "frametime.median": qsTr("Frametime mediano"),
        "frametime.p95": qsTr("Frametime P95"), "frametime.p99": qsTr("Frametime P99"),
        "frametime.p99.9": qsTr("Frametime P99,9"), "frametime.stddev": qsTr("Desvio do frametime"),
        "frametime.mad": qsTr("MAD do frametime"), "events.per_min": qsTr("Eventos/min"),
        "time.above_33ms": qsTr("Tempo acima de 33 ms"), "presentations": qsTr("Apresentações"),
        "losses": qsTr("Perdas"), "coverage": qsTr("Cobertura"),
        "cpu.utilization": qsTr("Utilização da CPU"), "gpu.utilization": qsTr("Utilização da GPU"),
        "cpu.frequency": qsTr("Frequência da CPU"), "gpu.temperature": qsTr("Temperatura da GPU"),
        "gpu.temperature.junction": qsTr("Hotspot da GPU"), "cpu.temperature.package": qsTr("Temperatura da CPU"),
        "vram.used_ratio": qsTr("Uso de VRAM"), "memory.used_ratio": qsTr("Uso de RAM"),
        "cpu.pressure.some.avg10": qsTr("Pressão da CPU"),
        "memory.pressure.some.avg10": qsTr("Pressão de memória"),
        "memory.pressure.full.avg10": qsTr("Pressão total de memória"),
        "storage.pressure.some.avg10": qsTr("Pressão de armazenamento"),
        "storage.read_bytes_per_s": qsTr("Leitura de disco"),
        "network.rx_bytes_per_s": qsTr("Recepção de rede"),
        "network.tx_bytes_per_s": qsTr("Envio de rede"),
        "gtt.used_ratio": qsTr("Uso de GTT"),
        "cpu.energy.package_watts": qsTr("Potência da CPU"),
        "gpu.power": qsTr("Potência da GPU"), "gpu.power.mean": qsTr("Potência média da GPU"),
        "gpu.power.max": qsTr("Potência máxima da GPU"), "gpu.energy": qsTr("Energia da GPU"),
        "gpu.presents_per_j": qsTr("Apresentações por joule"), "gpu.j_per_present": qsTr("Energia por apresentação"),
        "cpu.power.mean": qsTr("Potência média da CPU")
    }
    return Object.prototype.hasOwnProperty.call(names, id) ? names[id] : (fallback || qsTr("Métrica"))
}

function bytes(value) {
    if (value === undefined || value === null || !(value >= 0))
        return "—"
    const units = ["B", "KiB", "MiB", "GiB", "TiB"]
    let i = 0
    let v = Number(value)
    while (v >= 1024 && i < units.length - 1) {
        v /= 1024
        ++i
    }
    return measure(v, units[i], i === 0 || v >= 100 ? 0 : (v >= 10 ? 1 : 2))
}

function rate(value) {
    if (value === undefined || value === null || !(value >= 0))
        return "—"
    return bytes(value) + "/s"
}

function duration(seconds) {
    if (seconds === null || !Number.isFinite(seconds) || seconds < 0)
        return "—"
    const s = Math.floor(seconds)
    const h = Math.floor(s / 3600)
    const m = Math.floor((s % 3600) / 60)
    const r = s % 60
    if (h > 0)
        return qsTr("%1 h %2 min").arg(number(h, 0)).arg(number(m, 0))
    if (m > 0)
        return qsTr("%1 min %2 s").arg(number(m, 0)).arg(number(r, 0))
    return measure(r, "s", 0)
}

function metricAvailable(metric) {
    return !!(metric && metric.available === true)
}

function metricText(metric) {
    if (!metric)
        return "—"
    if (metric.available !== true)
        return "—"
    return metric.display || "—"
}

function storageMounted(device) {
    return !!(device && device.mount && String(device.mount).length > 0)
}

function storageOccupancy(device) {
    return storageMounted(device) && device.capacity > 0 && device.available
}

function groupStorage(devices) {
    const list = devices || []
    const disks = list.filter(d => d.kind === "disk")
    const others = list.filter(d => d.kind !== "disk")
    const used = {}
    const tree = disks.map(disk => {
        const children = others.filter(part => {
            const match = part.id.indexOf(disk.id) === 0 || part.name.indexOf(disk.id) === 0
            if (match)
                used[part.id] = true
            return match
        })
        return { disk: disk, children: children }
    })
    others.forEach(part => {
        if (!used[part.id])
            tree.push({ disk: part, children: [] })
    })
    return tree
}

function groupSensors(sensors) {
    const groups = []
    const index = {}
    const list = sensors || []
    for (let i = 0; i < list.length; ++i) {
        const sensor = list[i]
        const ctrl = sensor.controller && sensor.controller.length ? sensor.controller : ""
        const hw = sensor.hwmon && sensor.hwmon.length ? sensor.hwmon : ""
        const origin = sensor.origin && sensor.origin.length ? sensor.origin : ""
        const key = [ctrl || sensor.device, hw, origin].filter(s => s && s.length).join(" · ")
                    || (sensor.kind && sensor.kind.length ? sensor.kind
                    : (sensor.unit && sensor.unit.length ? sensor.unit : "outros"))
        if (index[key] === undefined) {
            index[key] = groups.length
            groups.push({ id: key, items: [] })
        }
        groups[index[key]].items.push(sensor)
    }
    return groups
}

function groupDevices(devices) {
    const groups = []
    const index = {}
    const list = devices || []
    for (let i = 0; i < list.length; ++i) {
        const device = list[i]
        const key = device.kind && device.kind.length ? device.kind : "outro"
        if (index[key] === undefined) {
            index[key] = groups.length
            groups.push({ id: key, items: [] })
        }
        groups[index[key]].items.push(device)
    }
    return groups
}

function panelColumns(width) {
    if (width >= 1280)
        return 4
    if (width >= 980)
        return 3
    if (width >= 640)
        return 2
    return 1
}

function operstateKind(state) {
    const s = String(state || "").toLowerCase()
    if (s === "up")
        return "active"
    if (s === "down" || s === "lowerlayerdown" || s === "notpresent")
        return "inactive"
    return "unknown"
}
