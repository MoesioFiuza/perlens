pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    id: page
    indexLabel: "06"
    title: I18n.network

    readonly property var rx: telemetry.metrics["network.rx_bytes_per_s"]
    readonly property var tx: telemetry.metrics["network.tx_bytes_per_s"]
    readonly property var retrans: telemetry.metrics["network.tcp.retrans_per_s"]
    readonly property var sockets: telemetry.metrics["network.sockets.tcp_inuse"]
    readonly property var stateLabels: ({
        "up": qsTr("Ativa"), "down": qsTr("Inativa"),
        "lowerlayerdown": qsTr("Camada inferior inativa"),
        "notpresent": qsTr("Ausente"), "testing": qsTr("Em teste"),
        "dormant": qsTr("Dormente"), "unknown": qsTr("Desconhecido")
    })

    PanelBody {
        id: body
        anchors.fill: parent
        readonly property bool compactRows: width < 880

        BidirectionalChart {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(184, Math.min(272, body.height * 0.34))
            title: telemetry.demonstration ? I18n.traffic : qsTr("Tráfego sem loopback")
            showReferences: true
            topLabel: qsTr("Recepção · RX")
            bottomLabel: qsTr("Envio · TX")
            topReading: Format.metricAvailable(page.rx) ? Format.rate(page.rx.value) : "—"
            bottomReading: Format.metricAvailable(page.tx) ? Format.rate(page.tx.value) : "—"
            valuesTop: Format.metricAvailable(page.rx) ? telemetry.series["network.rx_bytes_per_s"] || [] : []
            valuesBottom: Format.metricAvailable(page.tx) ? telemetry.series["network.tx_bytes_per_s"] || [] : []
            times: telemetry.seriesTimes["network.rx_bytes_per_s"] || []
            timesBottom: telemetry.seriesTimes["network.tx_bytes_per_s"] || []
            available: Format.metricAvailable(page.rx) || Format.metricAvailable(page.tx)
            emptyReason: telemetry.collectionPaused ? I18n.collectionPaused
                         : !page.rx && !page.tx ? I18n.waitingSample
                         : (page.rx && page.rx.reason) || (page.tx && page.tx.reason) || I18n.waitingRef
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space16
            Text {
                text: qsTr("Retransmissões TCP/s: %1").arg(Format.metricAvailable(page.retrans)
                                                          ? Format.number(page.retrans.value, 2) : "—")
                Layout.fillWidth: true
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                wrapMode: Text.Wrap
            }
            Text {
                text: qsTr("Sockets TCP em uso: %1").arg(Format.metricAvailable(page.sockets)
                                                         ? Format.number(page.sockets.value, 0) : "—")
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
        }

        PanelSection { title: I18n.interfaces }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            visible: telemetry.network.length > 0
            Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
            Repeater {
                model: telemetry.network.length
                ColumnLayout {
                    id: row
                    required property int index
                    readonly property var iface: telemetry.network[index] || ({})
                    readonly property bool headers: body.compactRows || index === 0
                    readonly property bool counters: iface.available === true
                    readonly property string stateText: page.stateLabels[iface.operstate] || iface.operstate || "—"
                    readonly property string kind: iface.kind === "other" ? qsTr("Outro") : I18n.kindLabel(iface.kind)
                    readonly property string errors: counters && iface.rxErrorsPerS >= 0 && iface.txErrorsPerS >= 0
                                                     && Number.isFinite(iface.rxErrorsPerS) && Number.isFinite(iface.txErrorsPerS)
                                                   ? Format.number(iface.rxErrorsPerS + iface.txErrorsPerS, 2) : "—"
                    readonly property string dropped: counters && iface.rxDropped >= 0 && iface.txDropped >= 0
                                                      && Number.isFinite(iface.rxDropped) && Number.isFinite(iface.txDropped)
                                                    ? Format.number(iface.rxDropped + iface.txDropped, 0) : "—"
                    Layout.fillWidth: true
                    spacing: Theme.space8
                    GridLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.space8
                        columns: body.compactRows ? 4 : 8
                        columnSpacing: Theme.space12
                        rowSpacing: Theme.space8
                        Cell {
                            label: I18n.name
                            value: row.iface.name || row.iface.id || "—"
                            header: row.headers
                            weight: 15
                            strong: true
                        }
                        Cell {
                            label: I18n.state
                            value: row.stateText
                            header: row.headers
                            weight: 18
                            ink: row.iface.operstate === "up" ? Theme.contrast : Theme.textSecondary
                            HoverHandler { id: stateHover }
                            ToolTip.visible: stateHover.hovered && !!row.iface.operstate
                            ToolTip.text: row.iface.operstate || ""
                        }
                        Cell {
                            label: I18n.type
                            value: row.kind
                            header: row.headers
                            weight: 10
                        }
                        Cell {
                            label: "MTU"
                            value: row.iface.mtu >= 0 ? Format.number(row.iface.mtu, 0) : "—"
                            header: row.headers
                            weight: 8
                            numeric: true
                        }
                        Cell {
                            label: qsTr("Recepção · RX")
                            value: row.counters ? Format.rate(row.iface.rx) : "—"
                            header: row.headers
                            weight: 14
                            numeric: true
                            ink: Theme.seriesA
                        }
                        Cell {
                            label: qsTr("Envio · TX")
                            value: row.counters ? Format.rate(row.iface.tx) : "—"
                            header: row.headers
                            weight: 14
                            numeric: true
                            ink: Theme.seriesB
                        }
                        Cell {
                            label: qsTr("Erros/s")
                            value: row.errors
                            header: row.headers
                            weight: 10
                            numeric: true
                        }
                        Cell {
                            label: qsTr("Descartes")
                            value: row.dropped
                            header: row.headers
                            weight: 11
                            numeric: true
                        }
                    }
                    Rectangle { Layout.fillWidth: true; implicitHeight: Theme.hairline; color: Theme.structure }
                }
            }
        }

        GeometricEmptyState {
            visible: telemetry.network.length === 0
            Layout.fillWidth: true
            title: telemetry.collectionPaused ? I18n.collectionPaused
                   : !page.rx && !page.tx ? I18n.waitingSample
                   : page.rx && !page.rx.available ? qsTr("Interfaces indisponíveis") : I18n.emptyIfaces
        }

        DiagnosticNotes { categoryFilter: "network" }
    }

    component Cell: ColumnLayout {
        id: cell
        required property string label
        required property string value
        required property bool header
        required property int weight
        property bool numeric: false
        property bool strong: false
        property color ink: Theme.text
        Layout.alignment: Qt.AlignTop
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: body.compactRows ? 1 : cell.weight
        spacing: Theme.space4
        Text {
            visible: cell.header
            Layout.fillWidth: true
            text: cell.label
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            horizontalAlignment: cell.numeric ? Text.AlignRight : Text.AlignLeft
            wrapMode: Text.Wrap
        }
        Text {
            Layout.fillWidth: true
            text: cell.value
            textFormat: Text.PlainText
            color: text === "—" ? Theme.unavailable : cell.ink
            font.family: Theme.fontMono
            font.pixelSize: Theme.meta
            font.weight: cell.strong ? Font.DemiBold : Font.Normal
            horizontalAlignment: cell.numeric ? Text.AlignRight : Text.AlignLeft
            wrapMode: Text.Wrap
        }
    }
}
