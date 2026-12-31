import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    id: page
    indexLabel: "05"
    title: I18n.storage

    readonly property var groups: Format.groupStorage(telemetry.storage)
    readonly property var readMetric: telemetry.metrics["storage.read_bytes_per_s"]
    readonly property var writeMetric: telemetry.metrics["storage.write_bytes_per_s"]
    readonly property bool reading: Format.metricAvailable(readMetric)
    readonly property bool writing: Format.metricAvailable(writeMetric)
    readonly property bool waiting: telemetry.collectionState === "idle"
    readonly property int maxCardWidth: 744
    readonly property int minCardWidth: 560

    component Caption: Text {
        color: Theme.textSecondary
        font.family: Theme.fontUi
        font.pixelSize: Theme.meta
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    component Value: Text {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: text === "—" ? Theme.unavailable : Theme.text
        font.family: Theme.fontMono
        font.pixelSize: Theme.body
        textFormat: Text.PlainText
        horizontalAlignment: Text.AlignRight
        wrapMode: Text.Wrap
    }

    component Rule: Rectangle {
        Layout.fillWidth: true
        implicitHeight: Theme.hairline
        color: Theme.structure
    }

    component Summary: RowLayout {
        id: summary
        required property string label
        required property var metric
        property bool pressure: false
        Layout.fillWidth: true
        Layout.preferredWidth: 190
        spacing: Theme.space8
        Caption { text: summary.label }
        Value {
            text: !Format.metricAvailable(summary.metric) ? "—"
                  : summary.pressure ? Format.storageMeasure(summary.metric.value, "%")
                                     : Format.storageMeasure(summary.metric.value, "", 0)
        }
        HoverHandler { id: summaryHover }
        ToolTip.visible: summaryHover.hovered && ToolTip.text.length > 0
        ToolTip.text: summary.metric && summary.metric.reason ? summary.metric.reason
                      : summary.pressure ? qsTr("Percentual médio de tempo com pelo menos uma tarefa em espera por I/O em 10 s.")
                                         : qsTr("Soma dos discos, sem contar as partições.")
    }

    component Volume: ColumnLayout {
        id: volume
        required property var device
        readonly property bool mounted: Format.storageMounted(device)
        readonly property bool hasSpace: Format.storageOccupancy(device)
        Layout.fillWidth: true
        spacing: Theme.space4

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space8
            Rectangle {
                implicitWidth: Theme.space8
                implicitHeight: Theme.space8
                rotation: 45
                color: Theme.structure
            }
            Value {
                Layout.preferredWidth: 1
                horizontalAlignment: Text.AlignLeft
                font.pixelSize: Theme.meta
                text: [volume.device.kind === "disk" ? "" : volume.device.name || volume.device.id,
                       volume.device.fstype, volume.device.mount].filter(s => !!s).join("  ·  ")
            }
            Value {
                Layout.fillWidth: false
                font.pixelSize: Theme.meta
                text: volume.hasSpace ? Format.bytes(volume.device.used) + " / " + Format.bytes(volume.device.capacity)
                                      : Format.bytes(volume.device.capacity)
            }
        }
        RowLayout {
            visible: volume.hasSpace
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space16
            spacing: Theme.space8
            CapacityBar {
                id: spaceBar
                Layout.fillWidth: true
                available: volume.hasSpace
                ratio: available ? volume.device.used / volume.device.capacity : 0
            }
            Value {
                Layout.fillWidth: false
                font.pixelSize: Theme.meta
                text: volume.hasSpace ? Format.percent(spaceBar.ratio) : "—"
            }
        }
        RowLayout {
            visible: volume.device.kind === "partition"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space16
            spacing: Theme.space8
            Caption { text: I18n.read; color: Theme.seriesA }
            Value { font.pixelSize: Theme.meta; text: Format.rate(volume.device.readRate) }
            Caption { Layout.leftMargin: Theme.space12; text: I18n.write; color: Theme.seriesB }
            Value { font.pixelSize: Theme.meta; text: Format.rate(volume.device.writeRate) }
        }
        Caption {
            Layout.leftMargin: Theme.space16
            Layout.fillWidth: true
            visible: !volume.hasSpace
            text: !volume.mounted ? qsTr("Sem montagem detectada")
                  : volume.device.status === "error" ? qsTr("Falha ao consultar espaço")
                  : volume.device.status === "permission-denied" ? I18n.accessDenied : qsTr("Uso de espaço indisponível")
            color: volume.device.status === "error" ? Theme.error
                   : volume.mounted ? Theme.warning : Theme.textSecondary
            HoverHandler { id: reasonHover }
            ToolTip.visible: reasonHover.hovered && !!volume.device.reason
            ToolTip.text: volume.device.reason || ""
        }
    }

    component DiskMetrics: ColumnLayout {
        id: disk
        required property var device
        Layout.fillWidth: true
        spacing: Theme.space8

        GridLayout {
            Layout.fillWidth: true
            columns: 4
            rowSpacing: Theme.space4
            columnSpacing: Theme.space12

            Caption { text: qsTr("I/O") }
            Caption { Layout.alignment: Qt.AlignRight; text: qsTr("Transferência") }
            Caption { Layout.alignment: Qt.AlignRight; text: qsTr("IOPS") }
            Caption { Layout.alignment: Qt.AlignRight; text: qsTr("Latência") }

            Caption { text: I18n.read; color: Theme.seriesA }
            Value { Layout.preferredWidth: 160; text: Format.rate(disk.device.readRate) }
            Value { Layout.preferredWidth: 112; text: Format.storageMeasure(disk.device.readIops, "", 0) }
            Value { Layout.preferredWidth: 132; text: Format.storageMeasure(disk.device.readLatencyMs, "ms", 2) }

            Caption { text: I18n.write; color: Theme.seriesB }
            Value { Layout.preferredWidth: 160; text: Format.rate(disk.device.writeRate) }
            Value { Layout.preferredWidth: 112; text: Format.storageMeasure(disk.device.writeIops, "", 0) }
            Value { Layout.preferredWidth: 132; text: Format.storageMeasure(disk.device.writeLatencyMs, "ms", 2) }
        }

        Rule {}
        GridLayout {
            Layout.fillWidth: true
            columns: 3
            columnSpacing: Theme.space16
            rowSpacing: Theme.space4
            Caption { text: qsTr("Ocupação de I/O") }
            Caption { text: qsTr("Fila média") }
            Caption { text: I18n.temperature }
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 180
                spacing: Theme.space8
                Value {
                    Layout.fillWidth: false
                    horizontalAlignment: Text.AlignLeft
                    text: Format.storageMeasure(disk.device.busyRatio, "%")
                }
                SegmentedGauge {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 104
                    Layout.preferredHeight: Theme.space8
                    available: Number.isFinite(disk.device.busyRatio) && disk.device.busyRatio >= 0
                    visible: available
                    value: available ? disk.device.busyRatio : 0
                }
            }
            Value {
                Layout.preferredWidth: 140
                horizontalAlignment: Text.AlignLeft
                text: Format.storageMeasure(disk.device.queueDepth, "", 2)
            }
            Value {
                Layout.preferredWidth: 140
                horizontalAlignment: Text.AlignLeft
                text: disk.device.temperatureAvailable ? Format.measure(disk.device.temperature, "°C") : "—"
            }
        }
        Caption {
            visible: disk.device.busyRatioRaw > 100
            text: qsTr("Ocupação bruta: %1").arg(Format.storageMeasure(disk.device.busyRatioRaw, "%"))
        }
    }

    PanelBody {
        id: body
        anchors.fill: parent

        BidirectionalChart {
            visible: page.groups.length > 0 || available || !!(page.readMetric && page.readMetric.status === "error")
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(160, Math.min(240, body.height * 0.32))
            compact: true
            title: qsTr("Fluxo dos discos")
            showReferences: true
            topLabel: I18n.read
            bottomLabel: I18n.write
            topReading: page.reading ? Format.rate(page.readMetric.value) : "—"
            bottomReading: page.writing ? Format.rate(page.writeMetric.value) : "—"
            valuesTop: page.reading ? telemetry.series["storage.read_bytes_per_s"] || [] : []
            valuesBottom: page.writing ? telemetry.series["storage.write_bytes_per_s"] || [] : []
            times: telemetry.seriesTimes["storage.read_bytes_per_s"] || []
            timesBottom: telemetry.seriesTimes["storage.write_bytes_per_s"] || []
            available: page.reading || page.writing
            emptyReason: telemetry.collectionPaused ? I18n.collectionPaused
                         : page.waiting ? I18n.waitingSample
                         : (page.readMetric && page.readMetric.reason) || (page.writeMetric && page.writeMetric.reason)
                           || I18n.seriesUnavailable
        }

        GridLayout {
            visible: page.groups.length > 0 || page.reading || page.writing
                     || Format.metricAvailable(telemetry.metrics["storage.pressure.some.avg10"])
            Layout.fillWidth: true
            Layout.maximumWidth: page.maxCardWidth
            Layout.alignment: Qt.AlignLeft
            columns: body.width >= page.minCardWidth ? 3 : 1
            columnSpacing: Theme.space24
            Summary { label: qsTr("IOPS de leitura"); metric: telemetry.metrics["storage.read_iops"] }
            Summary { label: qsTr("IOPS de escrita"); metric: telemetry.metrics["storage.write_iops"] }
            Summary {
                label: qsTr("PSI de I/O · 10 s")
                metric: telemetry.metrics["storage.pressure.some.avg10"]
                pressure: true
            }
        }

        GridLayout {
            visible: page.groups.length > 0
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignLeft
            Layout.maximumWidth: columns * page.maxCardWidth + (columns - 1) * columnSpacing
            columns: Math.max(1, Math.min(page.groups.length,
                              Math.floor((body.width + columnSpacing) / (page.minCardWidth + columnSpacing))))
            columnSpacing: Theme.space12
            rowSpacing: Theme.space12

            Repeater {
                model: page.groups.length
                GeometricFrame {
                    id: frame
                    required property int index
                    readonly property var group: page.groups[index] || ({ device: {}, partitions: [] })
                    readonly property var device: group.device
                    readonly property bool isDisk: device.kind === "disk"
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 600

                    ColumnLayout {
                        width: parent.width
                        spacing: Theme.space8
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.space12
                            Rectangle {
                                implicitWidth: Theme.space8
                                implicitHeight: Theme.space8
                                rotation: 45
                                color: frame.isDisk ? Theme.accent : Theme.structure
                            }
                            Caption {
                                text: frame.isDisk ? qsTr("Disco") : qsTr("Partição")
                                font.family: Theme.fontDisplay
                                font.pixelSize: Theme.subtitle
                                font.capitalization: Font.AllUppercase
                                font.weight: Font.DemiBold
                                color: Theme.text
                            }
                            Value {
                                visible: frame.isDisk
                                horizontalAlignment: Text.AlignLeft
                                text: frame.device.name || frame.device.id || "—"
                            }
                            Value {
                                visible: frame.isDisk && !Format.storageMounted(frame.device)
                                Layout.fillWidth: false
                                text: Format.bytes(frame.device.capacity)
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: frame.device.model || ""
                        }
                        DiskMetrics { visible: frame.isDisk; device: frame.device }
                        Volume {
                            visible: !frame.isDisk || Format.storageMounted(frame.device)
                            device: frame.device
                        }
                        Rule { visible: frame.group.partitions.length > 0 }
                        Caption {
                            visible: frame.group.partitions.length > 0
                            text: qsTr("Partições")
                            font.family: Theme.fontDisplay
                            font.pixelSize: Theme.subtitle
                        }
                        Repeater {
                            model: frame.group.partitions.length
                            Volume {
                                required property int index
                                Layout.leftMargin: Theme.space12
                                device: frame.group.partitions[index] || ({})
                            }
                        }
                    }
                }
            }
        }

        GeometricEmptyState {
            visible: page.groups.length === 0
            Layout.fillWidth: true
            Layout.maximumWidth: page.maxCardWidth
            title: telemetry.collectionPaused ? I18n.collectionPaused
                   : page.waiting ? I18n.waitingSample
                   : telemetry.collectionState === "not-implemented" ? I18n.unavailable
                   : I18n.emptyStorage
        }

        DiagnosticNotes { categoryFilter: "storage" }
    }
}
