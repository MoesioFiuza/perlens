import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import PerfLens

Item {
    id: root
    property var cpu
    property var gpu
    property var ram
    property var vram
    implicitWidth: 560
    implicitHeight: 560

    readonly property real cpuValue: cpu && cpu.available ? cpu.value : 0
    readonly property real gpuValue: gpu && gpu.available ? gpu.value : 0
    readonly property real ramValue: ram && ram.available ? ram.value : 0
    readonly property real vramValue: vram && vram.available ? vram.value : 0

    Shape {
        id: geometry
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.structure
            strokeWidth: 1
            startX: width / 2; startY: 8
            PathLine { x: width - 8; y: height / 2 }
            PathLine { x: width / 2; y: height - 8 }
            PathLine { x: 8; y: height / 2 }
            PathLine { x: root.width / 2; y: 8 }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.structure
            strokeWidth: 1
            startX: width * 0.18; startY: height * 0.18
            PathLine { x: width * 0.82; y: height * 0.18 }
            PathLine { x: width * 0.82; y: height * 0.82 }
            PathLine { x: width * 0.18; y: height * 0.82 }
            PathLine { x: root.width * 0.18; y: root.height * 0.18 }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.grid
            strokeWidth: 1
            startX: width * 0.30; startY: height * 0.30
            PathLine { x: width * 0.70; y: height * 0.30 }
            PathLine { x: width * 0.70; y: height * 0.70 }
            PathLine { x: width * 0.30; y: height * 0.70 }
            PathLine { x: root.width * 0.30; y: root.height * 0.30 }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.structure
            strokeWidth: 1
            startX: 8; startY: 8
            PathLine { x: width - 8; y: height - 8 }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.structure
            strokeWidth: 1
            startX: width - 8; startY: 8
            PathLine { x: 8; y: height - 8 }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.axis
            strokeWidth: 1
            startX: width / 2; startY: 0
            PathLine { x: width / 2; y: height }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: Theme.axis
            strokeWidth: 1
            startX: 0; startY: height / 2
            PathLine { x: width; y: height / 2 }
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: 108
        height: 108
        rotation: 45
        color: Theme.surface
        border.color: Theme.accent
        border.width: 1
    }

    Column {
        anchors.centerIn: parent
        spacing: 4
        z: 2
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: telemetry.demonstration ? "DEMO" : "COLETA"
            color: Theme.accent
            font.family: Theme.fontMono
            font.pixelSize: 11
            font.letterSpacing: 2
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: telemetry.collectionState
            color: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: 13
        }
    }

    QuadrantBlock {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: parent.width * 0.06
        width: parent.width * 0.32
        height: parent.height * 0.32
        title: "CPU"
        metric: root.cpu
        secondary: root.cpu && root.cpu.available ? (telemetry.metrics["cpu.frequency"].display + " " + telemetry.metrics["cpu.frequency"].unit) : ""
        alignRight: false
        alignBottom: false
    }
    QuadrantBlock {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: parent.width * 0.06
        width: parent.width * 0.32
        height: parent.height * 0.32
        title: "GPU"
        metric: root.gpu
        secondary: root.gpu && root.gpu.available ? (telemetry.metrics["gpu.temperature"].display + " " + telemetry.metrics["gpu.temperature"].unit) : ""
        alignRight: true
        alignBottom: false
    }
    QuadrantBlock {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: parent.width * 0.06
        width: parent.width * 0.32
        height: parent.height * 0.32
        title: "RAM"
        metric: root.ram
        secondary: root.ram && root.ram.available ? (telemetry.metrics["memory.used_bytes"].display + " " + telemetry.metrics["memory.used_bytes"].unit) : ""
        alignRight: false
        alignBottom: true
    }
    QuadrantBlock {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: parent.width * 0.06
        width: parent.width * 0.32
        height: parent.height * 0.32
        title: "VRAM"
        metric: root.vram
        secondary: root.vram && root.vram.available ? (telemetry.metrics["vram.used_bytes"].display + " " + telemetry.metrics["vram.used_bytes"].unit) : ""
        alignRight: true
        alignBottom: true
    }

    component QuadrantBlock: Item {
        property string title
        property var metric
        property string secondary
        property bool alignRight
        property bool alignBottom

        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: alignBottom ? undefined : parent.top
            anchors.bottom: alignBottom ? parent.bottom : undefined
            spacing: 6

            Text {
                text: title
                color: Theme.textSecondary
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
                font.letterSpacing: 2
                Layout.alignment: alignRight ? Qt.AlignRight : Qt.AlignLeft
            }
            MetricDisplay {
                metric: parent.parent.metric
                secondary: parent.parent.secondary
                align: alignRight ? Text.AlignRight : Text.AlignLeft
                Layout.fillWidth: true
            }
            SegmentedGauge {
                Layout.fillWidth: true
                Layout.preferredHeight: 10
                value: parent.parent.metric && parent.parent.metric.available ? parent.parent.metric.value : 0
                available: !!(parent.parent.metric && parent.parent.metric.available)
            }
        }
    }
}
