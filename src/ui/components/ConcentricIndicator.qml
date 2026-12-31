import QtQuick
import QtQuick.Controls
import PerfLens
import "../Format.js" as Format

Item {
    id: root
    required property var utilization
    required property var vram
    implicitWidth: 196
    implicitHeight: 196

    Canvas {
        anchors.fill: parent
        readonly property color track: Theme.structure
        readonly property color outer: Theme.seriesA
        readonly property color inner: Theme.seriesD
        readonly property real load: Format.metricAvailable(root.utilization) ? root.utilization.value : -1
        readonly property real memory: Format.metricAvailable(root.vram) ? root.vram.value : -1
        onLoadChanged: requestPaint()
        onMemoryChanged: requestPaint()
        onTrackChanged: requestPaint()
        onOuterChanged: requestPaint()
        onInnerChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.translate(width / 2, height / 2)
            const radius = Math.min(width, height) / 2 - 5
            // Length along the chamfered perimeter, starting at twelve o'clock.
            function ring(r, percent, ink, thickness) {
                const cut = r * 0.42
                const a = r - cut
                const pts = [[0,-r],[a,-r],[r,-a],[r,a],[a,r],[-a,r],[-r,a],[-r,-a],[-a,-r],[0,-r]]
                let left = (8 * a + 4 * Math.SQRT2 * cut) * Math.min(percent, 100) / 100
                ctx.beginPath()
                ctx.moveTo(0, -r)
                for (let i = 1; i < pts.length && left > 0; ++i) {
                    const start = pts[i-1], end = pts[i]
                    const dx = end[0] - start[0], dy = end[1] - start[1]
                    const length = Math.sqrt(dx * dx + dy * dy)
                    const f = Math.min(1, left / length)
                    ctx.lineTo(start[0] + f * dx, start[1] + f * dy)
                    left -= length
                }
                ctx.lineWidth = thickness
                ctx.strokeStyle = ink
                ctx.stroke()
            }
            ring(radius, 100, track, 2)
            ring(radius - 13, 100, track, 2)
            if (load > 0) ring(radius, load, outer, 7)
            if (memory > 0) ring(radius - 13, memory, inner, 5)
        }
    }

    Column {
        anchors.centerIn: parent
        spacing: Theme.space8
        Reading { label: I18n.utilization; metric: root.utilization; ink: Theme.seriesA }
        Reading { label: "VRAM"; metric: root.vram; ink: Theme.seriesD }
    }

    component Reading: Column {
        id: reading
        required property string label
        required property var metric
        required property color ink
        anchors.horizontalCenter: parent.horizontalCenter
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: reading.label
            color: reading.ink
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            font.weight: Font.DemiBold
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Format.metricAvailable(reading.metric) ? reading.metric.display + " %" : "—"
            color: Format.metricAvailable(reading.metric) ? Theme.text : Theme.unavailable
            font.family: Theme.fontMono
            font.pixelSize: 23
            Accessible.name: reading.label + ": " + text
        }
        HoverHandler { id: hover }
        ToolTip.visible: hover.hovered && !Format.metricAvailable(metric)
        ToolTip.text: (metric && metric.reason) || I18n.unavailable
    }
}
