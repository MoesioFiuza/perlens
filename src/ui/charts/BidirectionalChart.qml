import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property string title: ""
    property string topLabel: ""
    property string bottomLabel: ""
    property var valuesTop: []
    property var valuesBottom: []
    property var times: []
    property bool available: false
    property bool showReferences: false
    property string emptyReason: I18n.seriesUnavailable
    property bool compact: false
    readonly property bool canPlot: available && (!showReferences || valuesTop.length >= 2 || valuesBottom.length >= 2)
    implicitHeight: canPlot ? (compact ? 132 : 148) : (compact ? 56 : 64)
    implicitWidth: 280
    readonly property real scaleTop: {
        if (!showReferences || !available)
            return 1
        let peak = 1
        for (const series of [valuesTop, valuesBottom])
            for (const sample of series)
                peak = Math.max(peak, sample)
        const decade = Math.pow(10, Math.floor(Math.log10(peak)))
        return Math.ceil(peak / decade) * decade
    }

    function formatRate(value) {
        const units = ["B/s", "KiB/s", "MiB/s", "GiB/s", "TiB/s"]
        let i = 0
        while (value >= 1024 && i < units.length - 1) {
            value /= 1024
            ++i
        }
        return Number(value.toPrecision(3)).toLocaleString(Qt.locale("pt_BR"), "g", 3)
               + " " + units[i]
    }

    ShapeFrame {
        anchors.fill: parent
        cut: 8
        fill: Theme.surface
        stroke: Theme.structure
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.compact ? Theme.space8 : Theme.space12
        spacing: 4

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: root.title
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                font.letterSpacing: 1.2
                Layout.fillWidth: true
            }
            Text {
                text: root.topLabel + " / " + root.bottomLabel
                color: Theme.textSecondary
                font.family: Theme.fontUi
                font.pixelSize: 11
            }
            Text {
                visible: root.canPlot
                text: I18n.olderRecent
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: 10
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.canPlot
            ColumnLayout {
                Layout.fillHeight: true
                visible: root.showReferences
                AxisText { text: root.formatRate(root.scaleTop) }
                Item { Layout.fillHeight: true }
                AxisText { text: "0" }
                Item { Layout.fillHeight: true }
                AxisText { text: root.formatRate(root.scaleTop) }
            }
            SparklineItem {
                Layout.fillWidth: true
                Layout.fillHeight: true
                bidirectional: true
                values: root.available ? root.valuesTop : []
                valuesBelow: root.available ? root.valuesBottom : []
                timestamps: root.times || []
                stroke: Theme.seriesA
                strokeBelow: Theme.seriesB
                axisColor: Theme.axis
                autoRange: !root.showReferences
                minimum: 0
                maximum: root.scaleTop
                lineWidth: 1.6
            }
        }

        Text {
            visible: !root.canPlot
            Layout.fillWidth: true
            Layout.fillHeight: true
            text: root.available ? I18n.waitingMore : root.emptyReason
            color: Theme.unavailable
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            wrapMode: Text.WordWrap
            verticalAlignment: Text.AlignVCenter
        }
    }

    component AxisText: Text {
        Layout.alignment: Qt.AlignRight
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: 11
    }
}
