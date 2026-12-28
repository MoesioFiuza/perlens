import QtQuick
import QtQuick.Controls
import PerfLens

Item {
    id: root
    property var model
    property var columnWeights: [0.10, 0.34, 0.16, 0.12, 0.16, 0.12]
    property var numericColumns: [0, 3, 4]
    property int selectedRow: -1
    signal headerActivated(int column)
    signal rowActivated(int row)

    function columnWidth(column) {
        const weights = root.columnWeights
        const w = weights[column] !== undefined ? weights[column] : (1 / Math.max(1, weights.length))
        return Math.max(56, Math.floor(table.width * w))
    }

    function isNumeric(column) {
        return root.numericColumns.indexOf(column) !== -1
    }

    Column {
        anchors.fill: parent
        spacing: 0

        Row {
            id: header
            width: parent.width
            height: 32
            Repeater {
                model: root.model ? root.model.columnCount() : 0
                Item {
                    width: root.columnWidth(index)
                    height: 32
                    Text {
                        anchors.fill: parent
                        anchors.rightMargin: 8
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: root.isNumeric(index) ? Text.AlignRight : Text.AlignLeft
                        text: {
                            if (!root.model)
                                return ""
                            const label = root.model.headerData(index, Qt.Horizontal)
                            if (root.model.sortColumn === index)
                                return label + (root.model.sortOrder === 0 ? " ↑" : " ↓")
                            return label
                        }
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.meta
                        elide: Text.ElideRight
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width - 8
                        height: 1
                        color: Theme.structure
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.headerActivated(index)
                    }
                }
            }
        }

        TableView {
            id: table
            width: parent.width
            height: parent.height - header.height
            clip: true
            model: root.model
            boundsBehavior: Flickable.StopAtBounds
            columnSpacing: 0
            rowSpacing: 0
            columnWidthProvider: function (column) { return root.columnWidth(column) }
            rowHeightProvider: function () { return 28 }

            delegate: Rectangle {
                required property int row
                required property int column
                required property string display
                implicitWidth: 100
                implicitHeight: 28
                color: row === root.selectedRow ? Theme.hover
                       : (row % 2 === 0 ? "transparent" : Qt.rgba(Theme.hover.r, Theme.hover.g, Theme.hover.b, 0.45))
                Text {
                    anchors.fill: parent
                    anchors.rightMargin: 8
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: root.isNumeric(column) ? Text.AlignRight : Text.AlignLeft
                    text: display
                    color: {
                        if (column === 5 && display === "R")
                            return Theme.contrast
                        if (column === 5 && (display === "D" || display === "Z"))
                            return Theme.warning
                        return Theme.text
                    }
                    font.family: Theme.fontMono
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        root.selectedRow = row
                        root.rowActivated(row)
                    }
                }
            }

            onWidthChanged: Qt.callLater(forceLayout)
        }
    }

    GeometricEmptyState {
        visible: !root.model || root.model.count === 0
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 520)
        height: 120
        title: "Nenhum processo"
    }
}
