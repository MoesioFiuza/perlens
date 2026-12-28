.pragma library

// Logical units. Neighboring sectors start with the exact same seam; the
// inset below opens a constant-width joint without changing the edge angles.
var board = 632
var tileBox = 248
var half = tileBox / 2
var step = Math.PI / 4
var outer = 302
var outerJoint = 275
var innerJoint = 162
var inner = 127
var core = 120

function polar(radius, angle) {
    return Qt.point(Math.cos(angle) * radius, Math.sin(angle) * radius)
}

function angleFor(slot) {
    return -Math.PI / 2 + (slot - 1) * step
}

function inset(points, distance) {
    const result = []
    for (let i = 0; i < points.length; ++i) {
        const a = points[(i + points.length - 1) % points.length]
        const b = points[i]
        const c = points[(i + 1) % points.length]
        const ab = normal(a, b)
        const bc = normal(b, c)
        const factor = distance / (1 + ab.x * bc.x + ab.y * bc.y)
        result.push(Qt.point(b.x + factor * (ab.x + bc.x), b.y + factor * (ab.y + bc.y)))
    }
    return result
}

function normal(a, b) {
    const length = Math.hypot(b.x - a.x, b.y - a.y)
    return Qt.point((a.y - b.y) / length, (b.x - a.x) / length)
}

function sector(slot) {
    const a = angleFor(slot)
    const before = a - step / 2
    const after = a + step / 2
    return [polar(outerJoint, before), polar(outer, a), polar(outerJoint, after),
            polar(innerJoint, after), polar(inner, a), polar(innerJoint, before)]
}

function outline(distance) {
    const points = []
    for (let i = 1; i <= 8; ++i) {
        const a = angleFor(i)
        points.push(polar(outer, a), polar(outerJoint, a + step / 2))
    }
    return inset(points, -distance)
}

function makeParts() {
    const octagon = []
    for (let i = 1; i <= 8; ++i)
        octagon.push(polar(core, angleFor(i)))
    const result = [{ point: Qt.point(0, 0), vertices: octagon }]
    for (let i = 1; i <= 8; ++i) {
        const center = polar(219, angleFor(i))
        const points = inset(sector(i), 2)
        result.push({
            point: center,
            vertices: points.map(p => Qt.point(p.x - center.x, p.y - center.y))
        })
    }
    return result
}

var parts = makeParts()

function shifted(points, x, y) {
    return points.map(p => Qt.point(p.x + x, p.y + y))
}

// Maximal horizontal interval common to the top and bottom of one text line.
// The polygons are convex, so the resulting rectangle is inside the shape.
function band(points, y, height, padding) {
    const top = chord(points, y)
    const bottom = chord(points, y + height)
    const left = Math.max(top.left, bottom.left) + padding
    const right = Math.min(top.right, bottom.right) - padding
    return Qt.rect(left, y, Math.max(0, right - left), height)
}

function chord(points, y) {
    let left = Infinity
    let right = -Infinity
    for (let i = 0; i < points.length; ++i) {
        const a = points[i]
        const b = points[(i + 1) % points.length]
        if (y < Math.min(a.y, b.y) || y > Math.max(a.y, b.y))
            continue
        if (a.y === b.y) {
            left = Math.min(left, a.x, b.x)
            right = Math.max(right, a.x, b.x)
        } else {
            const x = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y)
            left = Math.min(left, x)
            right = Math.max(right, x)
        }
    }
    return { left: left, right: right }
}

function caption(points, center, isCore) {
    if (isCore)
        return [band(points, center - 16, 29, 11), band(points, center + 14, 33, 11),
                band(points, center + 48, 23, 11)]

    // Fit the three horizontal bands together, favoring a centered baseline.
    // This is computed only when the immutable geometry changes.
    let best = []
    let bestScore = -Infinity
    for (let offset = -20; offset <= 20; offset += 2) {
        const title = band(points, center - 45 + offset, 27, 8)
        const value = band(points, center - 18 + offset, 43, 8)
        const detail = band(points, center + 26 + offset, 22, 8)
        const score = Math.min(title.width / 140, value.width / 116, detail.width / 119)
                      - Math.abs(offset) * 0.001
        if (score > bestScore) {
            bestScore = score
            best = [title, value, detail]
        }
    }
    return best
}

var railWidth = 326
var railScale = 0.60
var compactOrder = [[1, 3, 5, 7], [2, 4, 6, 8]]

function makeDock() {
    const positions = [{ x: railWidth / 2, y: 62, scale: 0.43 }]
    for (let col = 0; col < 2; ++col) {
        let edge = 117 + 13 * col
        for (const slot of compactOrder[col]) {
            const vertices = parts[slot].vertices
            const left = Math.min(...vertices.map(p => p.x))
            const right = Math.max(...vertices.map(p => p.x))
            const top = Math.min(...vertices.map(p => p.y))
            const bottom = Math.max(...vertices.map(p => p.y))
            positions[slot] = {
                x: railWidth * (0.25 + 0.5 * col) - (left + right) * railScale / 2,
                y: edge - top * railScale,
                scale: railScale
            }
            edge += (bottom - top) * railScale + 6
        }
    }
    return positions
}

var dock = makeDock()
var dockHeight = Math.max(...dock.map((position, i) =>
    position.y + Math.max(...parts[i].vertices.map(vertex => vertex.y)) * position.scale))
