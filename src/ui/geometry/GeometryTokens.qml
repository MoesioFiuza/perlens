pragma Singleton
import QtQuick

QtObject {
    readonly property var families: ({
        cruciform: "Composições em quatro direções a partir de um centro.",
        concentric: "Camadas poligonais ou quadradas.",
        radial: "Distribuição em torno de um centro.",
        axial: "Distribuição bilateral em torno de um eixo.",
        modular: "Repetição organizada de unidades.",
        diametral: "Diagonais, losangos, recortes e interseções."
    })
    readonly property int anglePrimary: 45
    readonly property int angleOrthogonal: 90
    readonly property real ratioSquare: 1.0
    readonly property real ratioHalf: 0.5
    readonly property real ratioTwoThree: 2 / 3
    readonly property real ratioThreeFour: 3 / 4
}
