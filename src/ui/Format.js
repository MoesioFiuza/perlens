.pragma library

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
    const digits = v >= 100 ? 0 : (v >= 10 ? 1 : 2)
    return Number(v).toFixed(digits).replace(".", ",") + " " + units[i]
}

function rate(value) {
    if (value === undefined || value === null || !(value >= 0))
        return "—"
    return bytes(value) + "/s"
}

function duration(seconds) {
    if (!(seconds >= 0))
        return "—"
    const s = Math.floor(seconds)
    const h = Math.floor(s / 3600)
    const m = Math.floor((s % 3600) / 60)
    const r = s % 60
    if (h > 0)
        return h + "h " + String(m).padStart(2, "0") + "m"
    if (m > 0)
        return m + "m " + String(r).padStart(2, "0") + "s"
    return r + "s"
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
