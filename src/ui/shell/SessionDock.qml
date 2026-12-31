import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import PerfLens

Item {
    id: root
    implicitWidth: row.implicitWidth + Theme.space16
                   + (status.visible ? status.implicitWidth + Theme.space8 : 0)
                   + (operation.visible ? operation.implicitWidth + Theme.space8 : 0)
    implicitHeight: 40

    readonly property string recState: session.recorderState
    readonly property bool recording: recState === "recording"
    readonly property bool paused: recState === "paused"
    readonly property bool finishing: recState === "finalizing"
    readonly property bool replaying: session.overlay === "replay"
    readonly property bool capturing: recording || paused || finishing
    readonly property bool idle: !capturing && !replaying
    readonly property bool canRecord: session.exclusive
    readonly property string storage: session.storageState
    readonly property string restriction: storage === "update" ? qsTr("Atualização pendente")
        : storage === "locked" ? I18n.readOnly
        : storage === "newer" ? qsTr("Banco incompatível")
        : storage === "error" ? qsTr("Falha no banco") : ""

    function clockText() {
        const ns = root.replaying ? session.replayCursor : session.recordingElapsedNs
        const sec = Math.max(0, Math.floor(ns / 1e9))
        const h = Math.floor(sec / 3600)
        const m = Math.floor((sec % 3600) / 60)
        const s = sec % 60
        const pad = n => (n < 10 ? "0" : "") + n
        return pad(h) + ":" + pad(m) + ":" + pad(s)
    }

    ShapeFrame {
        id: frame
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: row.implicitWidth + Theme.space16
        cut: 8
        fill: Theme.surface
        stroke: root.recording ? Theme.accent : Theme.structure

        Row {
            id: row
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: Theme.space8
            spacing: Theme.space8
            height: 28

            Rectangle {
                visible: root.idle || root.capturing || root.replaying
                width: 8
                height: 8
                rotation: 45
                anchors.verticalCenter: parent.verticalCenter
                color: root.recording ? Theme.accent
                       : (root.paused || root.finishing ? Theme.warning
                       : (root.idle && !telemetry.demonstration ? Theme.accent : Theme.structure))
            }

            Text {
                visible: root.idle
                anchors.verticalCenter: parent.verticalCenter
                text: telemetry.collectionPaused ? I18n.collectionPaused
                    : telemetry.demonstration ? I18n.originDemo
                    : telemetry.collectionState === "live" ? I18n.liveOn
                    : telemetry.collectionState === "not-implemented" ? I18n.unavailable : qsTr("Iniciando")
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: 11
                font.letterSpacing: 1.0
                font.capitalization: Font.AllUppercase
            }

            Text {
                visible: root.recording || root.paused || root.finishing || root.replaying
                anchors.verticalCenter: parent.verticalCenter
                text: root.recording ? I18n.rec
                      : (root.paused ? qsTr("Pausado")
                      : (root.finishing ? I18n.finalizing : I18n.replay))
                color: root.recording ? Theme.accent : Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 11
                font.letterSpacing: 1.4
                font.capitalization: Font.AllUppercase
            }

            Text {
                visible: root.capturing || root.replaying
                anchors.verticalCenter: parent.verticalCenter
                text: root.clockText()
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 14
                font.letterSpacing: 1.2
                width: 88
            }

            GeometricButton {
                objectName: "sessionRecord"
                visible: root.idle
                compact: true
                text: I18n.record
                enabled: root.canRecord
                onActivated: commands.execute("capture.record")
            }
            GeometricButton {
                visible: root.recording || root.paused
                compact: true
                text: root.recording ? I18n.pauseRec : I18n.resume
                checked: root.recording
                onActivated: commands.execute(root.recording ? "capture.pause" : "capture.resume")
            }
            GeometricButton {
                visible: root.recording || root.paused
                compact: true
                text: I18n.stop
                onActivated: commands.execute("capture.stop")
            }
            GeometricButton {
                visible: root.recording || root.paused
                compact: true
                text: I18n.marker
                onActivated: commands.execute("capture.marker")
            }
        }
    }
    GeometricButton {
        id: status
        objectName: "sessionStorageStatus"
        anchors.left: frame.right
        anchors.leftMargin: Theme.space8
        anchors.verticalCenter: frame.verticalCenter
        visible: root.restriction.length > 0
        compact: true
        text: root.restriction
        outline: root.storage === "error" ? Theme.accent : Theme.warning
        foreground: outline
        onActivated: { details.operation = false; details.open() }
    }

    GeometricButton {
        id: operation
        anchors.left: status.visible ? status.right : frame.right
        anchors.leftMargin: Theme.space8
        anchors.verticalCenter: frame.verticalCenter
        visible: session.operationFailed
        compact: true
        text: qsTr("Falha na sessão")
        outline: Theme.accent
        foreground: outline
        onActivated: { details.operation = true; details.open() }
    }

    Popup {
        id: details
        property bool operation: false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, parent.width - Theme.space32)
        implicitHeight: detailsBody.implicitHeight + topPadding + bottomPadding
        modal: true
        focus: true
        padding: Theme.space16
        background: ShapeFrame {
            fill: Theme.surface
            stroke: details.operation || root.storage === "error" ? Theme.accent : Theme.warning
        }
        contentItem: ColumnLayout {
            id: detailsBody
            spacing: Theme.space12
            Text {
                text: details.operation ? operation.text : root.restriction
                color: Theme.text
                font.family: Theme.fontDisplay
                font.pixelSize: Theme.subtitle
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.text
                font.family: Theme.fontUi
                font.pixelSize: Theme.body
                text: details.operation ? qsTr("A operação não foi concluída. Consulte o log para identificar a falha.")
                    : root.storage === "update" ? qsTr("O banco de sessões está em uma versão anterior. Novas gravações, edições e associações estão bloqueadas. Atualize o banco com backup antes de gravar.")
                    : root.storage === "locked" ? qsTr("Outra instância está usando o banco. Feche-a e reabra o PerfLens para gravar.")
                    : root.storage === "newer" ? qsTr("O banco foi gravado por uma versão mais recente. Abra-o com uma versão compatível do PerfLens.")
                    : qsTr("Não foi possível habilitar a gravação. Consulte o log antes de tentar novamente.")
            }
            Text {
                visible: technical.visible && technical.checked
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textSecondary
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                text: qsTr("Schema %1 → %2\nAtualização manual após aprovação: perflens --migrate-sessions").arg(session.storageSchema).arg(session.requiredSchema)
            }
            RowLayout {
                Layout.fillWidth: true
                GeometricButton {
                    id: technical
                    objectName: "sessionStorageTechnical"
                    visible: root.storage === "update" && !details.operation
                    compact: true
                    text: checked ? qsTr("Ocultar detalhes") : qsTr("Detalhes técnicos")
                    onActivated: checked = !checked
                }
                Item { Layout.fillWidth: true }
                GeometricButton { text: I18n.close; compact: true; onActivated: details.close() }
            }
        }
        onClosed: technical.checked = false
    }
}
