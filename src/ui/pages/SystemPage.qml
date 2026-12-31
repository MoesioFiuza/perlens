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
                        GeometricButton {
                            id: instrumentationDetails
                            text: checked ? qsTr("Ocultar instrumentação") : I18n.instrumentation
                            compact: true
                            onActivated: checked = !checked
                        }
                        Repeater {
                            model: instrumentationDetails.checked ? [
                                { k: "Coleta", v: telemetry.instrumentation.totalMs !== undefined
                                    ? Format.number(telemetry.instrumentation.totalMs, 2) + " ms" : "—" },
                                { k: "Atraso", v: telemetry.instrumentation.lagMs !== undefined
                                    ? Format.number(telemetry.instrumentation.lagMs, 2) + " ms" : "—" },
                                { k: "Descartados", v: telemetry.instrumentation.dropped !== undefined
                                    ? String(telemetry.instrumentation.dropped) : "—" },
                                { k: "Amostras", v: telemetry.instrumentation.storedSamples !== undefined
                                    ? String(telemetry.instrumentation.storedSamples) : "—" },
                                { k: qsTr("CPU do PerfLens"), v: telemetry.instrumentation.selfCpuAvailable
                                    ? Format.number(telemetry.instrumentation.selfCpu, 2) + " %" : "—" },
                                { k: qsTr("Memória residente"), v: telemetry.instrumentation.selfRssAvailable
                                    ? Format.bytes(telemetry.instrumentation.selfRss) : "—" },
                                { k: qsTr("Memória proporcional"), v: telemetry.instrumentation.selfPssAvailable
                                    ? Format.bytes(telemetry.instrumentation.selfPss) : "—" },
                                { k: qsTr("Bytes escritos"), v: telemetry.instrumentation.selfWriteAvailable
                                    ? Format.bytes(telemetry.instrumentation.selfWrite) + " · "
                                      + Format.rate(telemetry.instrumentation.selfWritePerS) : "—" },
                                { k: "Lua", v: telemetry.instrumentation.luaMs !== undefined
                                    ? Format.number(telemetry.instrumentation.luaMs, 2) + " ms" : "—" },
                                { k: qsTr("Fila de gravação"), v: session.persistStats.queueDepth !== undefined
                                    ? String(session.persistStats.queueDepth) + " pico " + session.persistStats.queuePeak : "—" },
                                { k: qsTr("Espera na fila"), v: session.persistStats.queueWaitMs !== undefined
                                    ? Format.number(session.persistStats.queueWaitMs, 2) + " ms" : "—" },
                                { k: qsTr("Escrita em lote"), v: session.persistStats.writeBatchMs !== undefined
                                    ? Format.number(session.persistStats.writeBatchMs, 2) + " ms" : "—" },
                                { k: "Commit", v: session.persistStats.commitMs !== undefined
                                    ? Format.number(session.persistStats.commitMs, 2) + " ms" : "—" },
                                { k: "Checkpoint", v: session.persistStats.checkpointMs !== undefined
                                    ? Format.number(session.persistStats.checkpointMs, 2) + " ms" : "—" },
                                { k: qsTr("Registros/s"), v: session.persistStats.persistPerS !== undefined
                                    ? Format.number(session.persistStats.persistPerS, 1) : "—" },
                                { k: qsTr("Dados úteis/s"), v: Format.rate(session.persistStats.usefulBytesPerS) },
                                { k: qsTr("Taxa de escrita"), v: Format.rate(session.persistStats.ioWriteBytesPerS) },
                                { k: qsTr("Transações/s"), v: session.persistStats.txnPerS !== undefined
                                    ? Format.number(session.persistStats.txnPerS, 2) : "—" },
                                { k: qsTr("CPU da gravação"), v: session.persistStats.writerCpu !== undefined
                                    ? Format.number(session.persistStats.writerCpu, 2) + " %" : "—" },
                                { k: "Finalização", v: session.persistStats.finalizeMs !== undefined
                                    ? Format.number(session.persistStats.finalizeMs, 1) + " ms" : "—" },
                                { k: "Persistidas", v: String(session.persistStats.persisted || 0) },
                                { k: "Não persistidas", v: String(session.persistStats.dropped || 0) },
                                { k: "Base SQLite", v: Format.bytes(session.persistStats.dbBytes || 0) },
                                { k: "WAL", v: Format.bytes(session.persistStats.walBytes || 0) },
                                { k: "SHM", v: Format.bytes(session.persistStats.shmBytes || 0) },
                                { k: qsTr("Amostras/transação"), v: String(session.persistStats.snapshotsPerTxn || 0) },
                                { k: qsTr("Páginas do WAL"), v: session.persistStats.walFrames !== undefined
                                    ? String(session.persistStats.walFrames) + " ckpt "
                                      + String(session.persistStats.walCheckpointed || 0)
                                      + " pend. " + String(session.persistStats.walPending || 0) : "—" },
                                { k: "Último checkpoint", v: session.persistStats.checkpointResult || "—" },
                                { k: qsTr("Checkpoints"), v: String(session.persistStats.checkpointsFull || 0)
                                    + " parciais " + String(session.persistStats.checkpointsPartial || 0) },
                                { k: "Amplificação", v: session.persistStats.writeAmp !== undefined
                                    ? Format.number(session.persistStats.writeAmp, 1) + "×" : "—" },
                                { k: qsTr("Modo do diário"), v: session.persistStats.journalMode || "—" },
                                { k: qsTr("Sincronização"), v: session.persistStats.synchronous || "—" },
                                { k: qsTr("Checkpoint automático"), v: session.persistStats.walAutocheckpoint !== undefined
                                    ? String(session.persistStats.walAutocheckpoint) : "—" }
                            ] : []
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.k
                                    color: Theme.textSecondary
                                    font.family: Theme.fontUi
                                    font.pixelSize: 13
                                    Layout.preferredWidth: 160
                                    wrapMode: Text.WordWrap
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
                            model: instrumentationDetails.checked ? (telemetry.instrumentation.threads || []) : []
                            Text {
                                text: modelData.name + "  " + Format.number(modelData.cpu, 1) + " %"
                                color: Theme.textSecondary
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                Layout.fillWidth: true
                            }
                        }
                        Repeater {
                            model: instrumentationDetails.checked ? (telemetry.instrumentation.collectors || []) : []
                            Text {
                                text: modelData.id + (modelData.ran ? "  " + Format.number(modelData.ms, 2) + " ms" : "  (intervalo)")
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
