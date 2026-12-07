import QtQuick
import QtQuick.Controls

// Un icono de lo que sabe hacer un modelo, con su nombre al pasar por encima.
Rectangle {
    id: ability
    property string icon: ""
    property string tip: ""
    width: 24
    height: 24
    radius: 12
    color: Theme.control
    HxIcon {
        anchors.centerIn: parent
        name: ability.icon
        size: 13
        tone: Theme.textMuted
    }
    HoverHandler { id: abilityHover }
    ToolTip.visible: abilityHover.hovered
    ToolTip.text: ability.tip
    ToolTip.delay: 300
}
