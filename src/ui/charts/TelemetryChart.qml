import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import PerfLens
import "../Format.js" as Format

Item {
    id: root
    property string title: ""
    property var values: []
    property var times: []
    property color stroke: Theme.seriesA
    property bool available: false
    property bool showReferences: false
    property string emptyReason: I18n.seriesUnavailable
    property bool compact: false
    property bool percentScale: true
    property string unit: ""
    property real domainStart: 0
    property real domainEnd: 0
    property real cursorTime: -1
    property bool showCursor: false
    property var markers: []
    readonly property real seriesMin: {
        let m = Number.POSITIVE_INFINITY
        const v = root.values || []
        for (let i = 0; i < v.length; ++i)
            if (typeof v[i] === "number" && v[i] < m)
                m = v[i]
        return m === Number.POSITIVE_INFINITY ? 0 : m
    }
    readonly property real seriesMax: {
        let m = Number.NEGATIVE_INFINITY
        const v = root.values || []
        for (let i = 0; i < v.length; ++i)
            if (typeof v[i] === "number" && v[i] > m)
                m = v[i]
        return m === Number.NEGATIVE_INFINITY ? 1 : m
    }
    readonly property bool canPlot: available && (!showReferences || values.length >= 2)
    implicitHeight: canPlot ? (compact ? 118 : 132) : (compact ? 56 : 64)
    implicitWidth: 280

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
                visible: root.canPlot
                text: {
                    const t = root.times || []
                    if (t.length >= 2) {
                        const span = (Number(t[t.length - 1]) - Number(t[0])) / 1e9
                        const lab = Format.duration(span)
                        return "← " + lab + " · " + I18n.recent + " →"
                    }
                    return "← " + I18n.older + " · " + I18n.recent + " →"
                }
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
                AxisText {
                    text: root.percentScale ? "100 %"
                          : (Format.number(root.seriesMax, root.unit === "°C" || root.unit === "W" ? 0 : 1)
                             + (root.unit ? " " + root.unit : ""))
                }
                Item { Layout.fillHeight: true }
                AxisText {
                    text: root.percentScale ? "0 %"
                          : (Format.number(Math.min(0, root.seriesMin), root.unit === "°C" || root.unit === "W" ? 0 : 1)
                             + (root.unit ? " " + root.unit : ""))
                }
            }
            SparklineItem {
                Layout.fillWidth: true
                Layout.fillHeight: true
                values: root.available ? root.values : []
                timestamps: root.times || []
                stroke: root.stroke
                axisColor: Theme.axis
                autoRange: !root.percentScale
                minimum: 0
                maximum: 100
                lineWidth: 1.6
                domainStart: root.domainStart
                domainEnd: root.domainEnd
                cursorTime: root.cursorTime
                showCursor: root.showCursor
                markers: root.markers || []
                cursorColor: Theme.accent
            }
        }

        Text {
            visible: !root.canPlot
            Layout.fillWidth: true
            Layout.fillHeight: true
            text: root.available ? I18n.waitingMore : I18n.unavailable
            HoverHandler { id: reasonHover }
            ToolTip.visible: reasonHover.hovered && !root.available && !!root.emptyReason
            ToolTip.text: root.emptyReason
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
