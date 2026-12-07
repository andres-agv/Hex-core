import QtQuick
import QtQuick.Controls

// Una opción de una `SegmentBar`. `checked` dice si es la elegida; no se marca
// sola al pulsarla.
AbstractButton {
    id: segment
    property string hint: ""
    implicitWidth: segmentLabel.implicitWidth + 26
    implicitHeight: 30
    Accessible.name: text
    ToolTip.text: hint
    ToolTip.visible: hint !== "" && hovered
    ToolTip.delay: 600
    background: Rectangle {
        radius: Theme.radius - 2
        color: segment.checked ? (Theme.light ? Theme.card : Theme.controlHover) : "transparent"
    }
    contentItem: Label {
        id: segmentLabel
        text: segment.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: Theme.fontSettings
        font.weight: segment.checked ? Font.Medium : Font.Normal
        color: segment.checked ? Theme.accent : segment.hovered ? Theme.text : Theme.textMuted
    }
}
