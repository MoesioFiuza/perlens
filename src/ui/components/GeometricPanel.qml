import QtQuick
import PerfLens

// Painel geométrico dimensionado por fora.
//
// O tamanho vem do layout ou das âncoras de quem o usa; a área interna
// (`body`) ocupa o painel menos a margem. O conteúdo pode, por isso, usar
// `anchors.fill: parent`, listas, Flickable ou layouts que preenchem.
//
//     GeometricPanel {
//         Layout.fillWidth: true
//         Layout.fillHeight: true
//         ListView { anchors.fill: parent }
//     }
//
// GeometricFrame é o oposto: a altura sai do conteúdo, que deve ter altura
// própria e nunca ancorar ao contentor.
//
//     GeometricFrame {
//         width: parent.width
//         Column { width: parent.width }
//     }
Item {
    id: root
    property int cut: Theme.cut
    property int padding: Theme.space12
    property color fill: Theme.surface
    property color stroke: Theme.structure
    default property alias content: body.data
    readonly property alias body: body

    // Sem altura implícita derivada dos filhos: não há dependência circular.
    implicitWidth: 240
    implicitHeight: 160

    ShapeFrame {
        anchors.fill: parent
        cut: root.cut
        fill: root.fill
        stroke: root.stroke
    }

    Item {
        id: body
        anchors.fill: parent
        anchors.margins: root.padding
        clip: true
    }
}
