import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property var topology: []
    property var logicalCpus: []
    implicitHeight: Math.max(72, col.implicitHeight)

    function sampleUtil(prefix, index) {
        const key = prefix + index + ".utilization"
        const m = telemetry.metrics[key]
        if (m && m.available)
            return m.value
        return -1
    }

    function utilFor(index) {
        const list = root.logicalCpus || []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].index === index) {
                const u = list[i].utilization
                if (u && u.available)
                    return u.value
            }
        }
        const logical = sampleUtil("cpu.logical.", index)
        if (logical >= 0)
            return logical
        return sampleUtil("cpu.core.", index)
    }

    function freqFor(index) {
        const list = root.logicalCpus || []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].index === index) {
                const f = list[i].frequency
                if (f && f.available)
                    return f.display
                return ""
            }
        }
        return ""
    }

    function fillFor(value) {
        if (!(value >= 0))
            return Theme.structure
        if (value > 75)
            return Theme.accent
        if (value > 35)
            return Theme.contrast
        return Theme.grid
    }

    ColumnLayout {
        id: col
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: Theme.space8

        GeometricEmptyState {
            visible: !root.hasCores
            Layout.fillWidth: true
            Layout.preferredHeight: 72
            title: I18n.topologyMissing
        }

        Repeater {
            model: root.packages
            ColumnLayout {
                spacing: Theme.space8
                Layout.fillWidth: true
                Text {
                    text: modelData.label
                    color: Theme.text
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.body
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.space8
                    Repeater {
                        model: modelData.groups
                        Column {
                            spacing: 4
                            Text {
                                text: modelData.label
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                            Flow {
                                width: Math.min(root.width, 920)
                                spacing: 6
                                Repeater {
                                    model: modelData.cores
                                    Rectangle {
                                        id: coreCell
                                        width: 92
                                        height: 44
                                        color: Theme.surface
                                        border.color: Theme.structure
                                        border.width: 1

                                        property real coreUtil: {
                                            let peak = -1
                                            const logicals = modelData.logicals || []
                                            for (let i = 0; i < logicals.length; ++i) {
                                                const v = root.utilFor(logicals[i])
                                                if (v > peak)
                                                    peak = v
                                            }
                                            if (peak < 0)
                                                peak = root.utilFor(modelData.index)
                                            return peak
                                        }

                                        Rectangle {
                                            width: 4
                                            height: parent.height
                                            color: root.fillFor(coreCell.coreUtil)
                                        }

                                        Column {
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 6
                                            spacing: 2
                                            Text {
                                                text: modelData.display
                                                color: Theme.text
                                                font.family: Theme.fontMono
                                                font.pixelSize: 11
                                                elide: Text.ElideRight
                                                width: parent.width
                                            }
                                            Row {
                                                spacing: 4
                                                Repeater {
                                                    model: modelData.threads
                                                    Rectangle {
                                                        width: 7
                                                        height: 7
                                                        rotation: 45
                                                        color: {
                                                            const v = root.utilFor(modelData.index)
                                                            return v >= 0 ? root.fillFor(v) : Theme.structure
                                                        }
                                                    }
                                                }
                                                Text {
                                                    text: coreCell.coreUtil >= 0 ? Math.round(coreCell.coreUtil) + "%" : "—"
                                                    color: Theme.textSecondary
                                                    font.family: Theme.fontMono
                                                    font.pixelSize: 10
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
    }

    readonly property bool hasCores: packages.length > 0
    readonly property var packages: {
        const out = []
        function walk(node, acc) {
            if (!node)
                return
            if (node.kind === "package") {
                const groups = []
                const kids = node.children || []
                kids.forEach(child => {
                    if (child.kind === "ccd" || child.kind === "die") {
                        groups.push({
                            label: child.label,
                            cores: (child.children || []).filter(c => c.kind === "core").map(coreOf)
                        })
                    } else if (child.kind === "core") {
                        if (groups.length === 0)
                            groups.push({ label: I18n.cores, cores: [] })
                        groups[0].cores.push(coreOf(child))
                    }
                })
                acc.push({ label: node.label, groups })
            }
            (node.children || []).forEach(child => walk(child, acc))
        }
        function coreOf(core) {
            const threads = (core.children || []).filter(c => c.kind === "thread")
            const logicals = threads.map(t => t.index).filter(i => i >= 0)
            return {
                index: core.index,
                label: core.label,
                threads: threads,
                logicals: logicals,
                display: logicals.length ? logicals.join(" / ") : (core.label || "núcleo")
            }
        }
        const roots = root.topology || []
        roots.forEach(r => walk(r, out))
        return out
    }
}
