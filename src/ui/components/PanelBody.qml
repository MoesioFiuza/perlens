import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    default property alias content: column.data
    property alias spacing: column.spacing
    property int contentBottomMargin: Theme.space16

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + root.contentBottomMargin
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick

        ColumnLayout {
            id: column
            width: flick.width
            spacing: Theme.space12
        }
    }
}
