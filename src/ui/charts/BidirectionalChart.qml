import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

Item {
    id: root
    property string title: ""
    property string topLabel: ""
    property string bottomLabel: ""
    property string topReading: ""
    property string bottomReading: ""
    property var valuesTop: []
    property var valuesBottom: []
    property var times: []
    property var timesBottom: []
    property bool available: false
    property bool showReferences: false
    property string emptyReason: I18n.seriesUnavailable
    property bool compact: false
    readonly property bool hasReadings: topReading.length > 0 || bottomReading.length > 0
    readonly property bool canPlot: available && peak >= 0
    implicitHeight: hasReadings ? (compact ? 160 : 184)
                    : canPlot ? (compact ? 132 : 148) : (compact ? 56 : 64)
    implicitWidth: 280
    readonly property real peak: {
        let highest = -1
        for (const series of [valuesTop, valuesBottom]) {
            if (!series || series.length < 2)
                continue
            for (const sample of series) {
                // Marcadores de descontinuidade não são amostras de valor zero.
                if (Number.isFinite(sample))
                    highest = Math.max(highest, sample)
            }
        }
        return highest
    }
    readonly property real scaleTop: {
        // Arredondar para cima na unidade exibida, sem podar extremos.
        const maxRate = Math.max(1, peak)
        let unit = 1
        while (maxRate >= unit * 1024 && unit < Math.pow(1024, 4))
            unit *= 1024
        const step = maxRate < 10 * unit ? unit / 10 : unit
        return Math.max(maxRate, Math.ceil(maxRate / step) * step)
    }

    function formatRate(value) {
        const units = ["B/s", "KiB/s", "MiB/s", "GiB/s", "TiB/s"]
        let i = 0
        while (value >= 1024 && i < units.length - 1) {
            value /= 1024
            ++i
        }
        return Format.measure(value, units[i], Number.isInteger(value) ? 0 : 1)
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
            Layout.fillHeight: false
            Text {
                id: heading
                text: root.title
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                font.letterSpacing: 1.2
                Layout.fillWidth: true
            }
            Text {
                visible: !root.hasReadings && (!root.showReferences || (!root.canPlot && root.width >= 280))
                text: root.topLabel + " / " + root.bottomLabel
                color: Theme.textSecondary
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
            }
            Text {
                visible: root.canPlot && root.showReferences
                text: root.width - heading.implicitWidth >= 186 ? I18n.olderRecent : I18n.recent + " →"
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 1
            spacing: Theme.space8
            ColumnLayout {
                Layout.fillWidth: false
                Layout.fillHeight: true
                visible: root.canPlot && root.showReferences
                spacing: 0
                AxisText { text: root.formatRate(root.scaleTop) }
                Item { Layout.fillHeight: true }
                AxisText { visible: !root.hasReadings; text: root.topLabel; color: Theme.seriesA }
                Item { Layout.fillHeight: true }
                AxisText { text: "0" }
                Item { Layout.fillHeight: true }
                AxisText { visible: !root.hasReadings; text: root.bottomLabel; color: Theme.seriesB }
                Item { Layout.fillHeight: true }
                AxisText { text: root.formatRate(root.scaleTop) }
            }
            SparklineItem {
                visible: root.canPlot
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                bidirectional: true
                values: root.available ? root.valuesTop : []
                valuesBelow: root.available ? root.valuesBottom : []
                timestamps: root.times || []
                timestampsBelow: root.timesBottom || []
                stroke: Theme.seriesA
                strokeBelow: Theme.seriesB
                axisColor: Theme.axis
                autoRange: !root.showReferences
                minimum: 0
                maximum: root.scaleTop
                lineWidth: 1.6
            }
            Text {
                visible: !root.canPlot
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: root.available ? I18n.waitingMore : root.emptyReason
                textFormat: Text.PlainText
                color: Theme.unavailable
                font.family: Theme.fontUi
                font.pixelSize: Theme.meta
                wrapMode: Text.Wrap
                verticalAlignment: Text.AlignVCenter
            }
            ColumnLayout {
                visible: root.hasReadings
                Layout.fillWidth: false
                Layout.fillHeight: true
                Layout.preferredWidth: 168
                spacing: 0
                Reading { label: root.topLabel; value: root.topReading; ink: Theme.seriesA }
                Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.axis }
                Reading { label: root.bottomLabel; value: root.bottomReading; ink: Theme.seriesB }
            }
        }
    }

    component AxisText: Text {
        Layout.alignment: Qt.AlignRight
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
    }

    component Reading: ColumnLayout {
        id: reading
        required property string label
        required property string value
        required property color ink
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0
        Item { Layout.fillHeight: true }
        AxisText { text: reading.label; color: reading.ink }
        AxisText { text: reading.value; font.pixelSize: Theme.subtitle; color: Theme.text }
        Item { Layout.fillHeight: true }
    }
}
