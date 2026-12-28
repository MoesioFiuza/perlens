import QtQuick
import QtQuick.Layouts
import PerfLens

ColumnLayout {
    id: root
    property string categoryFilter: ""
    property bool compact: true
    spacing: Theme.space4
    Layout.fillWidth: true

    readonly property var items: {
        const out = []
        const list = telemetry.diagnostics || []
        for (let i = 0; i < list.length; ++i) {
            const d = list[i]
            if (root.categoryFilter.length && d.category !== root.categoryFilter)
                continue
            if (root.compact && !d.active)
                continue
            out.push(d)
        }
        return out
    }

    visible: items.length > 0
    Text {
        visible: items.length > 0
        text: I18n.observations
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        font.letterSpacing: 1.2
        Layout.fillWidth: true
    }
    Repeater {
        model: items
        Text {
            text: (modelData.active ? "●  " : "○  ") + modelData.title
            color: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: Theme.meta
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: telemetry.inspectDiagnostic(modelData.ruleId, modelData.startNs, modelData.windowSeconds)
            }
        }
    }
}
