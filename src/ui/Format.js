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

function storageMeasure(value, unit, digits = 1) {
    return Number.isFinite(value) && value >= 0 ? measure(value, unit, digits) : "—"
}

function storageOccupancy(device) {
    return storageMounted(device) && device.available === true
           && Number.isFinite(device.capacity) && device.capacity > 0
           && Number.isFinite(device.used) && device.used >= 0 && device.used <= device.capacity
}

function groupStorage(devices) {
    const list = devices || []
    const tree = []
    const byId = Object.create(null)
    for (const disk of list) {
        if (disk.kind !== "disk")
            continue
        const group = { device: disk, partitions: [] }
        byId[disk.id || disk.name] = group
        tree.push(group)
    }
    for (const part of list) {
        if (part.kind === "disk")
            continue
        // O kernel usa sda1 ou nvme0n1p1. Um prefixo também casaria sda com sdaa1.
        const id = part.id || part.name || ""
        const match = /^(.+\d)p[1-9]\d*$/.exec(id) || /^(.+\D)[1-9]\d*$/.exec(id)
        const group = part.kind === "partition" && match && byId[match[1]]
        if (group)
            group.partitions.push(part)
        else
            tree.push({ device: part, partitions: [] })
    }
    return tree
}

function groupSensors(sensors) {
    const groups = []
    const index = Object.create(null)
    const titles = [qsTr("CPU"), qsTr("GPU"), qsTr("SSD NVMe"), qsTr("Placa-mãe"), qsTr("Outros")]
    const totals = [0, 0, 0, 0, 0]
    const list = sensors || []
    for (const sensor of list) {
        const chip = String(sensor.id || "").split(".hwmon")[0].toLowerCase()
        const controller = sensor.controller || ""
        let category = 4
        if (["k10temp", "zenpower", "coretemp", "k8temp"].includes(chip)
            || controller === "x86_pkg_temp" || (!sensor.origin && sensor.id === "tctl"))
            category = 0
        else if (["amdgpu", "radeon", "nouveau", "i915", "xe"].includes(chip)
                 || (!sensor.origin && sensor.id === "edge" && sensor.label === "GPU Edge"))
            category = 1
        else if (chip === "nvme")
            category = 2
        else if (["asus_wmi_sensors", "asus_ec_sensors", "gigabyte_wmi", "asusec"].includes(chip)
                 || /^(motherboard|mainboard)$/i.test(controller))
            category = 3
        // A shared PCI ancestor is not enough to merge two different monitor chips.
        const key = [category, sensor.hwmon, controller, sensor.device].join("|")
        if (index[key] === undefined) {
            index[key] = groups.length
            groups.push({ category, ordinal: ++totals[category], items: [] })
        }
        groups[index[key]].items.push(sensor)
    }
    for (const group of groups)
        group.title = titles[group.category] + (totals[group.category] > 1 ? " " + group.ordinal : "")
    return groups.sort((a, b) => a.category - b.category || a.ordinal - b.ordinal)
}

function sensorLabel(sensor) {
    const id = String(sensor.id || "")
    const match = /^(.*)\.hwmon\d+\.(temp|fan|in|power)(\d+)$/.exec(id)
    if (match && sensor.label === match[1] + " " + match[2] + match[3]) {
        const labels = { temp: qsTr("Temperatura"), fan: qsTr("Ventoinha"),
                         in: qsTr("Tensão"), power: qsTr("Potência") }
        return labels[match[2]] + " " + match[3]
    }
    if (sensor.origin === "thermal")
        return qsTr("Zona térmica") + " " + sensor.hwmon.replace("thermal_zone", "")
    return sensor.label || "—"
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
