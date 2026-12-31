import QtQuick
import QtQuick.Controls
import QtQuick.Window
import PerfLens

ApplicationWindow {
    id: root
    width: 1600
    height: 1000
    minimumWidth: 960
    minimumHeight: 680
    readonly property bool wideOverview: currentPanel === 0 && stage.width >= 1480
    visible: true
    title: "perflens."
    color: Theme.background

    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/BarlowCondensed-Regular.ttf" }
    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/BarlowCondensed-Medium.ttf" }
    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/BarlowCondensed-SemiBold.ttf" }
    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/BarlowCondensed-Bold.ttf" }
    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/Inter-Variable.ttf" }
    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/IBMPlexMono-Regular.ttf" }
    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/IBMPlexMono-Medium.ttf" }
    FontLoader { source: "qrc:/qt/qml/PerfLens/fonts/IBMPlexMono-Bold.ttf" }

    Binding { target: Theme; property: "dark"; value: settings.dark }
    Binding { target: Theme; property: "reduceMotion"; value: settings.reduceMotion }

    property int currentPanel: 0
    property int lastTechnicalPanel: 1
    readonly property bool editingText: session.overlay === "frames" || activeFocusItem instanceof TextInput
                                        || activeFocusItem instanceof TextEdit

    Component { id: pageOverview; OverviewPage {} }
    Component { id: pageProcessor; ProcessorPage {} }
    Component { id: pageGpu; GpuPage {} }
    Component { id: pageMemory; MemoryPage {} }
    Component { id: pageStorage; StoragePage {} }
    Component { id: pageNetwork; NetworkPage {} }
    Component { id: pageProcesses; ProcessesPage {} }
    Component { id: pageSensors; SensorsPage {} }
    Component { id: pageSystem; SystemPage {} }
    readonly property var pageComponents: [
        pageOverview, pageProcessor, pageGpu, pageMemory, pageStorage,
        pageNetwork, pageProcesses, pageSensors, pageSystem
    ]

    header: AppHeader { }
    footer: AppFooter { }

    Item {
        id: stage
        anchors.fill: parent
        clip: true

        Flickable {
            id: overview
            anchors.fill: parent
            contentWidth: width
            contentHeight: history.y + history.height + Theme.space32
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            clip: true
            visible: kaleido.progress < 0.68
            enabled: root.currentPanel === 0 && kaleido.progress < 0.1 && !root.wideOverview
            opacity: Math.max(0, 1 - kaleido.progress / 0.68)

            Text {
                x: Theme.space32
                y: Theme.space24
                text: I18n.overviewIndex
                color: Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: Theme.meta
                font.letterSpacing: 1.4
            }

            GeometricButton {
                objectName: "historyLink"
                visible: !root.wideOverview
                anchors.horizontalCenter: parent.horizontalCenter
                y: kaleido.heroSize + Theme.space8
                compact: true
                text: "↓  " + I18n.history
                onActivated: {
                    overview.contentY = Math.min(history.y, overview.contentHeight - overview.height)
                }
            }

            Loader {
                id: history
                visible: !root.wideOverview
                width: Math.min(overview.width - Theme.space48, 1040)
                height: item ? item.implicitHeight : 0
                x: (overview.width - width) / 2
                y: kaleido.heroSize + 58
                active: kaleido.progress < 1 && !root.wideOverview
                sourceComponent: pageOverview
            }
        }

        OverviewWings {
            id: leftWing
            visible: root.wideOverview && kaleido.progress < 0.68
            opacity: overview.opacity
            x: 16
            y: 48
            width: Math.max(220, (stage.width - kaleido.heroSize) / 2 - 36)
            height: Math.min(kaleido.heroSize, stage.height - 72)
            side: "left"
        }

        OverviewWings {
            id: rightWing
            visible: root.wideOverview && kaleido.progress < 0.68
            opacity: overview.opacity
            width: Math.max(220, (stage.width - kaleido.heroSize) / 2 - 36)
            height: Math.min(kaleido.heroSize, stage.height - 72)
            x: stage.width - width - 16
            y: 48
            side: "right"
        }

        Text {
            visible: root.wideOverview && kaleido.progress < 0.4
            anchors.horizontalCenter: parent.horizontalCenter
            y: kaleido.heroSize + 10
            text: telemetry.hostname + "  ·  " + telemetry.uptime + "  ·  " + telemetry.intervalMs + " ms"
            color: Theme.textSecondary
            font.family: Theme.fontMono
            font.pixelSize: 11
        }

        Loader {
            id: pageLoader
            x: kaleido.railWidth + 18 * (1 - kaleido.panelReveal)
            width: parent.width - kaleido.railWidth
            height: parent.height
            opacity: kaleido.panelReveal
            visible: opacity > 0
            enabled: visible && root.currentPanel !== 0
            active: root.currentPanel !== 0 || visible
            sourceComponent: root.pageComponents[root.lastTechnicalPanel]
        }

        KaleidoscopeScene {
            id: kaleido
            anchors.fill: parent
            currentPanel: root.currentPanel
            heroSize: Math.min(640, width - Theme.space48, height - 60)
            scrollOffset: overview.contentY
            inputEnabled: root.currentPanel !== 0 || overview.contentY < heroSize * 0.6
            onSelected: index => root.currentPanel = index
            onReturnToInstrument: {
                overview.contentY = 0
                focusSlot(0, Qt.OtherFocusReason)
            }
            Component.onCompleted: focusSlot(0, Qt.OtherFocusReason)
        }
    }

    Shortcut { sequences: ["1"]; enabled: !root.editingText; onActivated: kaleido.activate(0) }
    Shortcut { sequences: ["2"]; enabled: !root.editingText; onActivated: currentPanel = 1 }
    Shortcut { sequences: ["3"]; enabled: !root.editingText; onActivated: currentPanel = 2 }
    Shortcut { sequences: ["4"]; enabled: !root.editingText; onActivated: currentPanel = 3 }
    Shortcut { sequences: ["5"]; enabled: !root.editingText; onActivated: currentPanel = 4 }
    Shortcut { sequences: ["6"]; enabled: !root.editingText; onActivated: currentPanel = 5 }
    Shortcut { sequences: ["7"]; enabled: !root.editingText; onActivated: currentPanel = 6 }
    Shortcut { sequences: ["8"]; enabled: !root.editingText; onActivated: currentPanel = 7 }
    Shortcut { sequences: ["9"]; enabled: !root.editingText; onActivated: currentPanel = 8 }
    Shortcut {
        sequences: ["Escape"]
        onActivated: {
            if (commands.paletteOpen)
                commands.paletteOpen = false
            else if (commands.coreOpen)
                commands.coreOpen = false
            else if (session.overlay === "library")
                session.setOverlay("")
            else if (session.overlay === "performance")
                session.setOverlay("library")
            else if (session.overlay === "frames") {
                session.setOverlay("")
                kaleido.focusSlot(root.currentPanel, Qt.OtherFocusReason)
            }
            else
                kaleido.activate(0)
        }
    }
    Shortcut { sequences: ["Ctrl+L"]; enabled: !root.editingText; onActivated: settings.toggleTheme() }
    Shortcut {
        sequences: ["Ctrl+K"]
        onActivated: commands.paletteOpen = !commands.paletteOpen
    }

    Connections {
        target: commands
        function onRequestPanel(index) { root.currentPanel = index }
    }

    Loader {
        anchors.fill: parent
        z: 20
        active: session.overlay === "library"
        sourceComponent: SessionLibrary {}
    }
    Loader {
        anchors.fill: parent
        z: 20
        active: session.overlay === "replay"
        sourceComponent: SessionReplay {}
    }
    Loader {
        anchors.fill: parent
        z: 20
        active: session.overlay === "compare"
        sourceComponent: SessionCompare {}
    }
    Loader {
        anchors.fill: parent
        z: 20
        active: session.overlay === "performance"
        sourceComponent: PerformanceComparison {}
    }
    Loader {
        anchors.fill: parent
        z: 21
        active: session.overlay === "frames"
        sourceComponent: FrameTrace { onClosed: kaleido.focusSlot(root.currentPanel, Qt.OtherFocusReason) }
    }
    Loader {
        anchors.fill: parent
        z: 21
        active: session.overlay === "hub"
        sourceComponent: CaptureHub {}
    }
    Loader {
        anchors.fill: parent
        z: 22
        active: luaStudio.open
        sourceComponent: LuaStudio {}
    }
    CommandPalette {
        anchors.fill: parent
        z: 50
    }

    onCurrentPanelChanged: {
        telemetry.setVisiblePanel(currentPanel)
        if (currentPanel !== 0)
            lastTechnicalPanel = currentPanel
        else
            overview.contentY = 0
        kaleido.focusSlot(currentPanel, Qt.OtherFocusReason)
    }
    Component.onCompleted: telemetry.setVisiblePanel(currentPanel)
}
