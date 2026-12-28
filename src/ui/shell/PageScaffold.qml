import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    property string indexLabel: "00"
    property string title: ""
    property string subtitle: ""
    default property alias content: body.data

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space8

        SectionHeader {
            Layout.fillWidth: true
            indexLabel: root.indexLabel
            title: root.title
            subtitle: root.subtitle
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
