import QtQuick
import QtQuick.Layouts
import PerfLens

Item {
    id: root
    implicitWidth: row.implicitWidth + Theme.space16
    implicitHeight: 40

    readonly property string recState: session.recorderState
    readonly property bool recording: recState === "recording"
    readonly property bool paused: recState === "paused"
    readonly property bool finishing: recState === "finalizing"
    readonly property bool replaying: session.overlay === "replay"
    readonly property bool capturing: recording || paused || finishing
    readonly property bool idle: !capturing && !replaying
    readonly property bool canRecord: session.exclusive
    readonly property string captureReason: {
        const a = session.lastError || ""
        if (a.length)
            return a
        if (root.canRecord)
            return ""
        const b = (session.persistStats && session.persistStats.lastError) || ""
        return b.length ? b : I18n.recordUnavailable
    }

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
        anchors.fill: parent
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
                text: telemetry.demonstration ? I18n.originDemo : I18n.liveOn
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
                      : (root.paused ? I18n.pauseRec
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

            Text {
                visible: root.idle && root.captureReason.length > 0
                anchors.verticalCenter: parent.verticalCenter
                text: root.captureReason
                color: Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: 10
                font.letterSpacing: 0.4
                elide: Text.ElideRight
                width: Math.min(implicitWidth, 280)
            }
            GeometricButton {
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
}
