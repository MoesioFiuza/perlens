import QtQuick
import QtQuick.Layouts
import PerfLens

ColumnLayout {
    id: root
    property string title: ""
    property string note: ""
    spacing: Theme.space8
    Layout.fillWidth: true

    Text {
        visible: root.title.length > 0
        text: root.title
        color: Theme.textSecondary
        font.family: Theme.fontMono
        font.pixelSize: Theme.meta
        font.letterSpacing: 1.4
        Layout.fillWidth: true
    }

    Text {
        visible: root.note.length > 0
        text: root.note
        color: Theme.textSecondary
        font.family: Theme.fontUi
        font.pixelSize: 11
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
}
