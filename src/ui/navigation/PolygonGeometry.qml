import QtQuick

QtObject {
    readonly property var kinds: [
        "octagon", "chamfer", "hex", "trap", "para", "pent", "hex_tall", "cut", "diamond"
    ]

    function kindFor(slot) {
        return kinds[Math.max(0, Math.min(8, slot))]
    }

    function inset(kind) {
        switch (kind) {
        case "octagon":
            return { l: 0.18, t: 0.16, r: 0.18, b: 0.16 }
        case "hex":
            return { l: 0.16, t: 0.10, r: 0.16, b: 0.10 }
        case "hex_tall":
            return { l: 0.18, t: 0.14, r: 0.18, b: 0.14 }
        case "trap":
            return { l: 0.16, t: 0.12, r: 0.16, b: 0.08 }
        case "para":
            return { l: 0.20, t: 0.10, r: 0.20, b: 0.10 }
        case "pent":
            return { l: 0.16, t: 0.22, r: 0.16, b: 0.10 }
        case "cut":
            return { l: 0.16, t: 0.10, r: 0.10, b: 0.12 }
        case "diamond":
            return { l: 0.24, t: 0.22, r: 0.24, b: 0.22 }
        case "chamfer":
        default:
            return { l: 0.08, t: 0.10, r: 0.08, b: 0.10 }
        }
    }

    function vertices(kind, w, h) {
        const x = 1
        const y = 1
        const r = Math.max(w - 1, 2)
        const b = Math.max(h - 1, 2)
        switch (kind) {
        case "octagon": {
            const a = Math.min(w, h) * 0.29
            return [
                { x: a, y: y }, { x: w - a, y: y }, { x: r, y: a }, { x: r, y: h - a },
                { x: w - a, y: b }, { x: a, y: b }, { x: x, y: h - a }, { x: x, y: a }
            ]
        }
        case "hex":
            return [
                { x: w * 0.22, y: y }, { x: w * 0.78, y: y }, { x: r, y: h * 0.38 }, { x: r, y: h * 0.62 },
                { x: w * 0.78, y: b }, { x: w * 0.22, y: b }, { x: x, y: h * 0.62 }, { x: x, y: h * 0.38 }
            ]
        case "hex_tall":
            return [
                { x: w * 0.50, y: y }, { x: w * 0.86, y: h * 0.18 }, { x: r, y: h * 0.50 }, { x: w * 0.86, y: h * 0.82 },
                { x: w * 0.50, y: b }, { x: w * 0.14, y: h * 0.82 }, { x: x, y: h * 0.50 }, { x: w * 0.14, y: h * 0.18 }
            ]
        case "trap":
            return [
                { x: w * 0.16, y: y }, { x: w * 0.50, y: y }, { x: w * 0.84, y: y }, { x: r, y: h * 0.52 },
                { x: r, y: b }, { x: w * 0.50, y: b }, { x: x, y: b }, { x: x, y: h * 0.52 }
            ]
        case "para":
            return [
                { x: w * 0.18, y: y }, { x: w * 0.58, y: y }, { x: r, y: y }, { x: w * 0.90, y: h * 0.50 },
                { x: w * 0.82, y: b }, { x: w * 0.42, y: b }, { x: x, y: b }, { x: w * 0.10, y: h * 0.50 }
            ]
        case "pent":
            return [
                { x: w * 0.50, y: y }, { x: w * 0.78, y: h * 0.20 }, { x: r, y: h * 0.42 }, { x: w * 0.82, y: b },
                { x: w * 0.50, y: b }, { x: w * 0.18, y: b }, { x: x, y: h * 0.42 }, { x: w * 0.22, y: h * 0.20 }
            ]
        case "cut":
            return [
                { x: w * 0.28, y: y }, { x: w * 0.70, y: y }, { x: r, y: y }, { x: r, y: h * 0.72 },
                { x: w * 0.70, y: b }, { x: w * 0.10, y: b }, { x: x, y: h * 0.78 }, { x: x, y: h * 0.22 }
            ]
        case "diamond":
            return [
                { x: w * 0.50, y: y }, { x: w * 0.75, y: h * 0.25 }, { x: r, y: h * 0.50 }, { x: w * 0.75, y: h * 0.75 },
                { x: w * 0.50, y: b }, { x: w * 0.25, y: h * 0.75 }, { x: x, y: h * 0.50 }, { x: w * 0.25, y: h * 0.25 }
            ]
        case "chamfer":
        default: {
            const c = Math.min(w, h) * 0.12
            return [
                { x: c, y: y }, { x: w * 0.55, y: y }, { x: r, y: y }, { x: r, y: h - c },
                { x: r - c, y: b }, { x: w * 0.40, y: b }, { x: x, y: b }, { x: x, y: c }
            ]
        }
        }
    }
}
