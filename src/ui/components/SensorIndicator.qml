import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

ColumnLayout {
    id: root
    required property var sensor
    readonly property string label: Format.sensorLabel(sensor)
    readonly property bool available: sensor.available === true
    spacing: Theme.space4
    HoverHandler { id: hover }
    ToolTip.visible: hover.hovered && ToolTip.text.length > 0
    ToolTip.text: {
        const limit = sensor.critical ? qsTr("Limite crítico: %1 %2").arg(sensor.critical).arg(sensor.unit) : ""
        const details = [sensor.label !== label ? sensor.label : "", sensor.id,
                         sensor.controller, sensor.device, sensor.origin]
        return [details.filter((s, i) => s && details.indexOf(s) === i).join(" · "), limit,
                !available ? sensor.reason : ""].filter(Boolean).join("\n")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space8
        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: root.label
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.textSecondary
            font.family: Theme.fontUi
            font.pixelSize: Theme.body
        }
        Text {
            text: root.available ? root.sensor.display + " " + root.sensor.unit : "—"
            color: root.available ? Theme.text : Theme.unavailable
            font.family: Theme.fontMono
            font.pixelSize: 18
            Accessible.name: root.label + ": " + text
        }
    }
    Text {
        visible: !root.available
        Layout.fillWidth: true
        text: root.sensor.status === "permission-denied" ? I18n.accessDenied
              : root.sensor.status === "error" ? qsTr("Falha na leitura") : I18n.unavailable
        color: root.sensor.status === "error" ? Theme.error : Theme.warning
        font.family: Theme.fontUi
        font.pixelSize: Theme.meta
        wrapMode: Text.WordWrap
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.grid }
}
