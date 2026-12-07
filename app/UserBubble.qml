import QtQuick
import QtQuick.Controls

// Lo que escribió la persona: una burbuja a la derecha y, si la memoria
// guardó algo de ello, un disquete a su lado.
Rectangle {
    id: bubble
    objectName: "userBubble"
    // Lo escrito, si guardó algo la memoria y lo más que puede medir.
    property string text: ""
    property bool remembered: false
    property real maxWidth: 0
    width: Math.min(mineText.implicitWidth + 32, maxWidth)
    height: mineText.height + 22
    radius: 16
    color: Theme.surface
    // Sin texto, solo el disquete: lo guardado se ve
    // en Configuración › Memoria.
    HxIcon {
        objectName: "rememberedMark"
        visible: bubble.remembered
        name: "save"
        size: 14
        tone: Theme.textMuted
        anchors.right: parent.left
        anchors.rightMargin: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        HoverHandler { id: rememberedHover }
        ToolTip.text: qsTr("Saved to memory")
        ToolTip.visible: rememberedHover.hovered
        ToolTip.delay: 500
    }
    TextEdit {
        id: mineText
        x: 16
        y: 11
        width: parent.width - 32
        text: bubble.text
        wrapMode: TextEdit.Wrap
        readOnly: true
        selectByMouse: true
        textFormat: TextEdit.PlainText
        font.pixelSize: Theme.fontChat
        color: Theme.text
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
    }
}
