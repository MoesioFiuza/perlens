pragma Singleton
import QtQuick

QtObject {
    id: theme

    property bool dark: false
    property bool reduceMotion: false

    readonly property color background: dark ? "#141414" : "#E8E7E2"
    readonly property color surface: dark ? "#202020" : "#F5F4F0"
    readonly property color text: dark ? "#E8E7E2" : "#191919"
    readonly property color textSecondary: dark ? "#A5A39E" : "#555555"
    readonly property color structure: dark ? "#454545" : "#A5A39E"
    readonly property color contrast: dark ? "#F5F4F0" : "#191919"
    readonly property color accent: dark ? "#E3454D" : "#C9242E"

    readonly property color border: structure
    readonly property color axis: structure
    readonly property color grid: dark ? "#2A2A2A" : "#D6D4CE"
    readonly property color selection: accent
    readonly property color focus: contrast
    readonly property color hover: dark ? "#2A2A2A" : "#EDECE7"
    readonly property color warning: dark ? "#D7A441" : "#8A6A12"
    readonly property color error: dark ? "#7EC8C4" : "#215F5C"
    readonly property color unavailable: textSecondary
    readonly property color seriesA: accent
    readonly property color seriesB: contrast
    readonly property color seriesC: dark ? "#A5A39E" : "#555555"
    readonly property color seriesD: dark ? "#E8E7E2" : "#191919"

    readonly property int space4: 4
    readonly property int space8: 8
    readonly property int space12: 12
    readonly property int space16: 16
    readonly property int space24: 24
    readonly property int space32: 32
    readonly property int space48: 48

    readonly property int gridColumns: 12
    readonly property int cut: 10
    readonly property int hairline: 1
    readonly property int structureWidth: 1

    readonly property int display: 56
    readonly property int pageTitle: 40
    readonly property int metric: 44
    readonly property int subtitle: 20
    readonly property int body: 15
    readonly property int meta: 12

    readonly property string fontDisplay: "Barlow Condensed"
    readonly property string fontUi: "Inter"
    readonly property string fontMono: "IBM Plex Mono"

    readonly property int motion: reduceMotion ? 1 : 180
    readonly property int motionFast: reduceMotion ? 1 : 120
    readonly property int motionSlow: reduceMotion ? 1 : 220
    readonly property int motionHover: reduceMotion ? 1 : 150
    readonly property int motionAlign: reduceMotion ? 1 : 380
    readonly property int motionRebuild: reduceMotion ? 1 : 480
}
