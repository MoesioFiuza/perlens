import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "06"
    title: I18n.network

    PanelBody {
        anchors.fill: parent

        BidirectionalChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            Layout.maximumHeight: 160
            compact: true
            title: I18n.traffic
            showReferences: true
            topLabel: I18n.download
            bottomLabel: I18n.upload
            valuesTop: telemetry.series["network.rx_bytes_per_s"] || []
            valuesBottom: telemetry.series["network.tx_bytes_per_s"] || []
            times: telemetry.seriesTimes["network.rx_bytes_per_s"] || []
            available: !!(telemetry.metrics["network.rx_bytes_per_s"] && telemetry.metrics["network.rx_bytes_per_s"].available)
            emptyReason: telemetry.metrics["network.rx_bytes_per_s"] && telemetry.metrics["network.rx_bytes_per_s"].reason
                         ? telemetry.metrics["network.rx_bytes_per_s"].reason
                         : I18n.waitingRef
        }

        PanelSection {
            title: I18n.interfaces
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                height: 22
                spacing: Theme.space8
                Text { text: I18n.name; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 88 }
                Text { text: I18n.state; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 64 }
                Text { text: I18n.type; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 72 }
                Text { text: "Rx"; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 88; horizontalAlignment: Text.AlignRight }
                Text { text: "Tx"; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 88; horizontalAlignment: Text.AlignRight }
                Text { text: "Err/s"; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight }
                Text { text: "Drop"; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 48; horizontalAlignment: Text.AlignRight }
                Text { text: "MTU"; color: Theme.textSecondary; font.family: Theme.fontMono; font.pixelSize: 11; Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight }
                Item { Layout.fillWidth: true }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.structure }

            Repeater {
                model: telemetry.network
                RowLayout {
                    Layout.fillWidth: true
                    height: 22
                    spacing: Theme.space8
                    Text {
                        text: modelData.name
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 88
                        elide: Text.ElideRight
                    }
                    Text {
                        text: {
                            const k = Format.operstateKind(modelData.operstate)
                            if (k === "active") return I18n.ifUp
                            if (k === "inactive") return I18n.ifDown
                            return modelData.operstate || "desconhecido"
                        }
                        color: Format.operstateKind(modelData.operstate) === "active" ? Theme.contrast : Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 64
                    }
                    Text {
                        text: {
                            const k = modelData.kind
                            if (k === "wireless") return I18n.wireless
                            if (k === "ethernet") return I18n.ethernet
                            if (k === "loopback") return I18n.loopback
                            return k || "—"
                        }
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 72
                    }
                    Text {
                        text: Format.rate(modelData.rx)
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 88
                        horizontalAlignment: Text.AlignRight
                    }
                    Text {
                        text: Format.rate(modelData.tx)
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 88
                        horizontalAlignment: Text.AlignRight
                    }
                    Text {
                        text: (modelData.rxErrorsPerS >= 0 || modelData.txErrorsPerS >= 0)
                              ? ((modelData.rxErrorsPerS > 0 ? modelData.rxErrorsPerS : 0)
                                 + (modelData.txErrorsPerS > 0 ? modelData.txErrorsPerS : 0)).toLocaleString(Qt.locale(), "f", 2)
                              : "—"
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 56
                        horizontalAlignment: Text.AlignRight
                    }
                    Text {
                        text: String(Math.round((modelData.rxDropped || 0) + (modelData.txDropped || 0)))
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 48
                        horizontalAlignment: Text.AlignRight
                    }
                    Text {
                        text: modelData.mtu > 0 ? String(modelData.mtu) : "—"
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        Layout.preferredWidth: 44
                        horizontalAlignment: Text.AlignRight
                    }
                    Item { Layout.fillWidth: true }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space16
            Text {
                text: "TCP retrans " + ((telemetry.metrics["network.tcp.retrans_per_s"] && telemetry.metrics["network.tcp.retrans_per_s"].available)
                      ? telemetry.metrics["network.tcp.retrans_per_s"].display + "/s" : "—")
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            Text {
                text: "TCP inuse " + ((telemetry.metrics["network.sockets.tcp_inuse"] && telemetry.metrics["network.sockets.tcp_inuse"].available)
                      ? telemetry.metrics["network.sockets.tcp_inuse"].display : "—")
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
        }

        GeometricEmptyState {
            visible: telemetry.network.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 88
            title: I18n.emptyIfaces
        }

        DiagnosticNotes { categoryFilter: "network" }
    }
}
