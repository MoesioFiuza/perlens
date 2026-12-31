import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "05"
    title: I18n.storage

    PanelBody {
        anchors.fill: parent

        BidirectionalChart {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            Layout.maximumHeight: 160
            compact: true
            title: I18n.flow
            showReferences: true
            topLabel: I18n.read
            bottomLabel: I18n.write
            valuesTop: telemetry.series["storage.read_bytes_per_s"] || []
            valuesBottom: telemetry.series["storage.write_bytes_per_s"] || []
            times: telemetry.seriesTimes["storage.read_bytes_per_s"] || []
            available: !!(telemetry.metrics["storage.read_bytes_per_s"] && telemetry.metrics["storage.read_bytes_per_s"].available)
            emptyReason: telemetry.metrics["storage.read_bytes_per_s"] && telemetry.metrics["storage.read_bytes_per_s"].reason
                         ? telemetry.metrics["storage.read_bytes_per_s"].reason
                         : I18n.waitingRef
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space16
            Text {
                text: "PSI IO some "
                      + ((telemetry.metrics["storage.pressure.some.avg10"] && telemetry.metrics["storage.pressure.some.avg10"].available)
                         ? telemetry.metrics["storage.pressure.some.avg10"].display + " %" : "—")
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
            Text {
                text: "IOPS agg "
                      + ((telemetry.metrics["storage.read_iops"] && telemetry.metrics["storage.read_iops"].available)
                         ? Math.round(telemetry.metrics["storage.read_iops"].value) + " r / " : "— / ")
                      + ((telemetry.metrics["storage.write_iops"] && telemetry.metrics["storage.write_iops"].available)
                         ? Math.round(telemetry.metrics["storage.write_iops"].value) + " w" : "—")
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
            }
        }

        Repeater {
            model: Format.groupStorage(telemetry.storage)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.space8

                GeometricFrame {
                    Layout.fillWidth: true
                    ColumnLayout {
                        width: parent.width
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: modelData.disk.name
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.body
                                Layout.fillWidth: true
                            }
                            Text {
                                text: (modelData.disk.kind || "bloco").toUpperCase()
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                            }
                        }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: width >= 720 ? 4 : 2
                            columnSpacing: Theme.space8
                            rowSpacing: 2
                            Text {
                                text: (modelData.disk.model ? modelData.disk.model + "  ·  " : "")
                                      + Format.bytes(modelData.disk.capacity)
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                                Layout.columnSpan: 2
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                text: Format.rate(modelData.disk.readRate) + " r  ·  "
                                      + Format.rate(modelData.disk.writeRate) + " w"
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                                Layout.fillWidth: true
                            }
                            Text {
                                text: Math.round(modelData.disk.readIops || 0) + " / "
                                      + Math.round(modelData.disk.writeIops || 0) + " IOPS"
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                            }
                            Text {
                                text: (modelData.disk.readLatencyMs > 0 ? Format.number(modelData.disk.readLatencyMs, 2) : "—")
                                      + " / "
                                      + (modelData.disk.writeLatencyMs > 0 ? Format.number(modelData.disk.writeLatencyMs, 2) : "—")
                                      + " ms"
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                            }
                            Text {
                                text: "fila " + (modelData.disk.queueDepth >= 0 ? Format.number(modelData.disk.queueDepth, 2) : "—")
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                            }
                            Text {
                                text: {
                                    const vis = modelData.disk.busyRatio
                                    const raw = modelData.disk.busyRatioRaw
                                    if (vis < 0)
                                        return "ocupação —"
                                    const extra = (raw > 100.5) ? ("  bruto " + Format.number(raw, 0) + " %") : ""
                                    return "ocupação " + Format.number(vis, 0) + " %" + extra
                                }
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                            }
                            Text {
                                visible: modelData.disk.temperatureAvailable
                                text: Format.number(modelData.disk.temperature, 0) + " °C"
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: Theme.meta
                            }
                        }
                        Text {
                            visible: !Format.storageMounted(modelData.disk)
                            text: I18n.unmounted
                            color: Theme.textSecondary
                            font.family: Theme.fontUi
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        CapacityBar {
                            visible: Format.storageOccupancy(modelData.disk)
                            Layout.fillWidth: true
                            available: true
                            ratio: modelData.disk.capacity > 0 ? modelData.disk.used / modelData.disk.capacity : 0
                            label: Math.round(100 * modelData.disk.used / Math.max(1, modelData.disk.capacity)) + " %  ·  "
                                   + Format.bytes(modelData.disk.used) + " / " + Format.bytes(modelData.disk.capacity)
                        }
                    }
                }

                Repeater {
                    model: modelData.children
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space16
                        spacing: Theme.space8
                        Rectangle {
                            width: 8
                            height: 8
                            rotation: 45
                            color: Theme.structure
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 8
                        }
                        GeometricFrame {
                            Layout.fillWidth: true
                            ColumnLayout {
                                width: parent.width
                                spacing: 4
                                Text {
                                    text: modelData.name
                                          + (modelData.fstype ? "  ·  " + modelData.fstype : "")
                                          + (modelData.mount ? "  ·  " + modelData.mount : "")
                                    color: Theme.text
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                                CapacityBar {
                                    visible: Format.storageOccupancy(modelData)
                                    Layout.fillWidth: true
                                    available: true
                                    ratio: modelData.capacity > 0 ? modelData.used / modelData.capacity : 0
                                    label: Math.round(100 * modelData.used / Math.max(1, modelData.capacity)) + " %  ·  "
                                           + Format.bytes(modelData.used) + " / " + Format.bytes(modelData.capacity)
                                }
                                Text {
                                    visible: !Format.storageOccupancy(modelData)
                                    text: modelData.mount ? (modelData.reason || I18n.occupancyNA)
                                                          : I18n.unmounted
                                    color: Theme.textSecondary
                                    font.family: Theme.fontUi
                                    font.pixelSize: 11
                                }
                                Text {
                                    text: Format.rate(modelData.readRate) + " / " + Format.rate(modelData.writeRate)
                                    color: Theme.textSecondary
                                    font.family: Theme.fontMono
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }
            }
        }

        GeometricEmptyState {
            visible: telemetry.storage.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 88
            title: I18n.emptyStorage
        }

        DiagnosticNotes { categoryFilter: "storage" }
    }
}
