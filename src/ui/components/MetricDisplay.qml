import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import PerfLens

Item {
    id: root
    property string label: ""
    property var metric: ({ display: "—", unit: "", available: false, reason: "", status: "unavailable" })
    property string secondary: ""
    property int align: Text.AlignHCenter
    property int valueSize: Theme.metric

    HoverHandler { id: metricHover }
    ToolTip.visible: metricHover.hovered && !!root.metric && !root.metric.available && !!root.metric.reason
    ToolTip.text: root.metric ? (root.metric.reason || "") : ""

    implicitHeight: col.implicitHeight
    implicitWidth: 160

    ColumnLayout {
        id: col
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: 2

        Text {
            text: root.label
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            font.letterSpacing: 1.6
            font.capitalization: Font.AllUppercase
            Layout.alignment: root.align === Text.AlignHCenter ? Qt.AlignHCenter : (root.align === Text.AlignRight ? Qt.AlignRight : Qt.AlignLeft)
        }
        RowLayout {
            spacing: Theme.space8
            Layout.alignment: root.align === Text.AlignHCenter ? Qt.AlignHCenter : (root.align === Text.AlignRight ? Qt.AlignRight : Qt.AlignLeft)
            Text {
                text: root.metric && root.metric.display ? root.metric.display : "—"
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: (root.metric && root.metric.display && root.metric.display.length > 14)
                                ? Theme.body : root.valueSize
                font.weight: Font.Medium
                font.preferShaping: false
                wrapMode: Text.WrapAnywhere
                Layout.fillWidth: true
                Layout.maximumWidth: root.width > 0 ? root.width : 200
            }
            Text {
                text: root.metric && root.metric.available && root.metric.unit ? root.metric.unit : ""
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.subtitle
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: 8
            }
        }
        Text {
            visible: (root.secondary && root.secondary.length) || (root.metric && !root.metric.available)
            text: root.metric && !root.metric.available
                  ? I18n.unavailable
                  : root.secondary
            color: root.metric && !root.metric.available ? Theme.unavailable : Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            wrapMode: Text.WordWrap
            horizontalAlignment: root.align
            Layout.fillWidth: true
        }
    }
}
