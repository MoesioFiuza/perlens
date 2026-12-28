import QtQuick
import QtQuick.Layouts
import PerfLens
import "../Format.js" as Format

PageScaffold {
    indexLabel: "09"
    title: I18n.system

    PanelBody {
        anchors.fill: parent

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 900 ? 2 : 1
            columnSpacing: Theme.space12
            rowSpacing: Theme.space12
            Layout.alignment: Qt.AlignTop

            GeometricFrame {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                ColumnLayout {
                    width: parent.width
                    spacing: 6
                    Text {
                        text: I18n.host
                        color: Theme.textSecondary
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.meta
                        font.letterSpacing: 1.4
                    }
                    Repeater {
                        model: [
                            { k: I18n.machine, v: telemetry.hostname },
                            { k: I18n.distro, v: telemetry.distribution },
                            { k: I18n.kernel, v: telemetry.kernel },
                            { k: I18n.arch, v: telemetry.architecture },
                            { k: I18n.graphicalSession, v: telemetry.session },
                            { k: I18n.application, v: "perflens. " + telemetry.appVersion },
                            { k: I18n.uptime, v: telemetry.uptime },
                            { k: I18n.interval, v: telemetry.intervalMs + " ms" },
                            { k: I18n.mode, v: telemetry.demonstration ? I18n.demonstration : I18n.modeLive }
                        ]
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: modelData.k
                                color: Theme.textSecondary
                                font.family: Theme.fontUi
                                font.pixelSize: 13
                                Layout.preferredWidth: 132
                            }
                            Text {
                                text: modelData.v && String(modelData.v).length ? modelData.v : "—"
                                color: Theme.text
                                font.family: Theme.fontMono
                                font.pixelSize: 13
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: Theme.space12
                Text {
                    text: I18n.devices
                    color: Theme.textSecondary
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.meta
                    font.letterSpacing: 1.4
                }
                Repeater {
                    model: Format.groupDevices(telemetry.devices)
                    GeometricFrame {
                        Layout.fillWidth: true
                        ColumnLayout {
                            width: parent.width
                            spacing: 6
                            Text {
                                text: modelData.id
                                color: Theme.accent
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                font.letterSpacing: 1.2
                                font.capitalization: Font.AllUppercase
                            }
                            Repeater {
                                model: modelData.items
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        text: modelData.name
                                        color: Theme.text
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.body
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        text: [modelData.vendor, modelData.driver, modelData.notes].filter(s => s && s.length).join(" · ")
                                        color: Theme.textSecondary
                                        font.family: Theme.fontUi
                                        font.pixelSize: Theme.meta
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }
                    }
                }
                GeometricFrame {
                    Layout.fillWidth: true
                    ColumnLayout {
                        width: parent.width
                        spacing: 6
                        Text {
                            text: I18n.instrumentation
                            color: Theme.textSecondary
                            font.family: Theme.fontMono
                            font.pixelSize: Theme.meta
                            font.letterSpacing: 1.4
                        }
                        Repeater {
                            model: [
                                { k: "Coleta", v: telemetry.instrumentation.totalMs !== undefined
                                    ? Number(telemetry.instrumentation.totalMs).toFixed(2) + " ms" : "—" },
                                { k: "Atraso", v: telemetry.instrumentation.lagMs !== undefined
                                    ? Number(telemetry.instrumentation.lagMs).toFixed(2) + " ms" : "—" },
                                { k: "Descartados", v: telemetry.instrumentation.dropped !== undefined
                                    ? String(telemetry.instrumentation.dropped) : "—" },
                                { k: "Amostras", v: telemetry.instrumentation.storedSamples !== undefined
                                    ? String(telemetry.instrumentation.storedSamples) : "—" },
                                { k: "CPU próprio", v: telemetry.instrumentation.selfCpuAvailable
                                    ? Number(telemetry.instrumentation.selfCpu).toFixed(2) + " %" : "—" },
                                { k: "RSS próprio", v: telemetry.instrumentation.selfRssAvailable
                                    ? Format.bytes(telemetry.instrumentation.selfRss) : "—" },
                                { k: "Lua", v: telemetry.instrumentation.luaMs !== undefined
                                    ? Number(telemetry.instrumentation.luaMs).toFixed(2) + " ms" : "—" },
                                { k: "Fila persist.", v: session.persistStats.queueDepth !== undefined
                                    ? String(session.persistStats.queueDepth) + " pico " + session.persistStats.queuePeak : "—" },
                                { k: "Espera fila", v: session.persistStats.queueWaitMs !== undefined
                                    ? Number(session.persistStats.queueWaitMs).toFixed(2) + " ms" : "—" },
                                { k: "Escrita lote", v: session.persistStats.writeBatchMs !== undefined
                                    ? Number(session.persistStats.writeBatchMs).toFixed(2) + " ms" : "—" },
                                { k: "Commit", v: session.persistStats.commitMs !== undefined
                                    ? Number(session.persistStats.commitMs).toFixed(2) + " ms" : "—" },
                                { k: "Checkpoint", v: session.persistStats.checkpointMs !== undefined
                                    ? Number(session.persistStats.checkpointMs).toFixed(2) + " ms" : "—" },
                                { k: "Registos/s", v: session.persistStats.persistPerS !== undefined
                                    ? Number(session.persistStats.persistPerS).toFixed(1) : "—" },
                                { k: "Úteis/s", v: Format.bytes(session.persistStats.usefulBytesPerS || 0) + "/s" },
                                { k: "write_bytes/s", v: Format.bytes(session.persistStats.ioWriteBytesPerS || 0) + "/s" },
                                { k: "Txn/s", v: session.persistStats.txnPerS !== undefined
                                    ? Number(session.persistStats.txnPerS).toFixed(2) : "—" },
                                { k: "CPU writer", v: session.persistStats.writerCpu !== undefined
                                    ? Number(session.persistStats.writerCpu).toFixed(2) + " %" : "—" },
                                { k: "Finalização", v: session.persistStats.finalizeMs !== undefined
                                    ? Number(session.persistStats.finalizeMs).toFixed(1) + " ms" : "—" },
                                { k: "Persistidas", v: String(session.persistStats.persisted || 0) },
                                { k: "Não persistidas", v: String(session.persistStats.dropped || 0) },
                                { k: "Base SQLite", v: Format.bytes(session.persistStats.dbBytes || 0) },
                                { k: "WAL", v: Format.bytes(session.persistStats.walBytes || 0) },
                                { k: "SHM", v: Format.bytes(session.persistStats.shmBytes || 0) },
                                { k: "Snapshots/txn", v: String(session.persistStats.snapshotsPerTxn || 0) },
                                { k: "Frames WAL", v: session.persistStats.walFrames !== undefined
                                    ? String(session.persistStats.walFrames) + " ckpt "
                                      + String(session.persistStats.walCheckpointed || 0)
                                      + " pend. " + String(session.persistStats.walPending || 0) : "—" },
                                { k: "Último checkpoint", v: session.persistStats.checkpointResult || "—" },
                                { k: "Ckpt completos", v: String(session.persistStats.checkpointsFull || 0)
                                    + " parciais " + String(session.persistStats.checkpointsPartial || 0) },
                                { k: "Amplificação", v: session.persistStats.writeAmp !== undefined
                                    ? Number(session.persistStats.writeAmp).toFixed(1) + "×" : "—" },
                                { k: "journal_mode", v: session.persistStats.journalMode || "—" },
                                { k: "synchronous", v: session.persistStats.synchronous || "—" },
                                { k: "wal_autocheckpoint", v: session.persistStats.walAutocheckpoint !== undefined
                                    ? String(session.persistStats.walAutocheckpoint) : "—" }
                            ]
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.k
                                    color: Theme.textSecondary
                                    font.family: Theme.fontUi
                                    font.pixelSize: 13
                                    Layout.preferredWidth: 132
                                }
                                Text {
                                    text: modelData.v
                                    color: Theme.text
                                    font.family: Theme.fontMono
                                    font.pixelSize: 13
                                    Layout.fillWidth: true
                                }
                            }
                        }
                        Repeater {
                            model: telemetry.instrumentation.collectors || []
                            Text {
                                text: modelData.id + (modelData.ran ? "  " + Number(modelData.ms).toFixed(2) + " ms" : "  (intervalo)")
                                      + (modelData.failures ? "  ·  " + modelData.failures + " falhas" : "")
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                Layout.fillWidth: true
                            }
                        }
                    }
                }
                GeometricEmptyState {
                    visible: telemetry.devices.length === 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: 72
                    title: I18n.emptyHardware
                }

                DiagnosticNotes { categoryFilter: "system" }
            }
        }
    }
}
