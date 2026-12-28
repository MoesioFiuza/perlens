import QtQuick

QtObject {
    readonly property var kinds: [
        "octagon", "chamfer", "hex", "trap", "para", "pent", "hex_tall", "cut", "diamond"
    ]

    readonly property int compactRail: 320
    readonly property int compactGap: 6
    readonly property int compactPad: 10
    readonly property int compactTileH: 86
    readonly property int compactCoreH: 100
    readonly property int compactStagger: 28

    function compactHeight() {
        const pad = compactPad
        const gap = compactGap
        return pad + compactCoreH + gap + compactStagger + 4 * compactTileH + 3 * gap + pad
    }

    function overview(width, height) {
        const w = Math.max(width, 1)
        const h = Math.max(height, 1)
        const gap = 6
        const pad = 12
        const x0 = pad
        const y0 = pad
        const innerW = w - pad * 2
        const innerH = h - pad * 2

        const row1 = Math.max(118, innerH * 0.31)
        const row3 = Math.max(110, innerH * 0.29)
        const row2 = Math.max(126, innerH - row1 - row3 - gap * 2)
        const y1 = y0 + row1 + gap
        const y2 = y1 + row2 + gap

        const cpuW = Math.max(220, (innerW - gap) * 0.57)
        const gpuW = innerW - gap - cpuW
        const sideW = Math.max(176, Math.min(260, (innerW - gap * 2) * 0.235))
        const coreW = innerW - sideW * 2 - gap * 2
        const fourth = (innerW - gap * 3) / 4

        function slot(s, x, y, tw, th) {
            return {
                x: x,
                y: y,
                w: tw,
                h: th,
                kind: kinds[s],
                rot: 0
            }
        }

        return [
            slot(0, x0 + sideW + gap, y1, coreW, row2),
            slot(1, x0, y0, cpuW, row1),
            slot(2, x0 + cpuW + gap, y0, gpuW, row1),
            slot(3, x0, y1, sideW, row2),
            slot(4, x0 + sideW + gap + coreW + gap, y1, sideW, row2),
            slot(5, x0, y2, fourth, row3),
            slot(6, x0 + fourth + gap, y2, fourth, row3),
            slot(7, x0 + (fourth + gap) * 2, y2, fourth, row3),
            slot(8, x0 + (fourth + gap) * 3, y2, fourth, row3)
        ]
    }

    function focused(width, height, selectedSlot) {
        const rail = Math.min(Math.max(width, 1), compactRail)
        const pad = compactPad
        const gap = compactGap
        const colW = (rail - pad * 2 - gap) / 2
        const coreW = rail - pad * 2
        const coreH = compactCoreH
        const tileH = compactTileH
        const stagger = compactStagger
        const startY = pad + coreH + gap

        function slot(s, x, y, tw, th) {
            const selected = selectedSlot === s
            return {
                x: x + (selected ? 3 : 0),
                y: y + (selected ? -2 : 0),
                w: tw - (selected ? 6 : 0),
                h: th + (selected ? 4 : 0),
                kind: kinds[s],
                rot: 0
            }
        }

        const placed = []
        placed[0] = slot(0, pad, pad, coreW, coreH)
        const left = [1, 3, 5, 7]
        const right = [2, 4, 6, 8]
        for (let i = 0; i < 4; ++i) {
            placed[left[i]] = slot(left[i], pad, startY + i * (tileH + gap), colW, tileH)
            placed[right[i]] = slot(right[i], pad + colW + gap,
                                    startY + stagger + i * (tileH + gap), colW, tileH)
        }
        return [placed[0], placed[1], placed[2], placed[3], placed[4], placed[5], placed[6], placed[7], placed[8]]
    }

    function mix(a, b, t, slot) {
        const k = Math.max(0, Math.min(1, t))
        const kick = Math.sin(k * Math.PI) * (slot % 2 === 0 ? 5 : -5)
        return {
            x: a.x + (b.x - a.x) * k,
            y: a.y + (b.y - a.y) * k,
            w: a.w + (b.w - a.w) * k,
            h: a.h + (b.h - a.h) * k,
            kind: b.kind,
            rot: kick * (k > 0.04 && k < 0.96 ? 1 : 0)
        }
    }
}
