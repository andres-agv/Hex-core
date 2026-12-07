import QtQuick
import QtQuick.Controls

// Un trozo de texto de la respuesta del modelo, ya en HTML.
TextEdit {
    objectName: "modelMessage"
    // El trozo de `Markdown.pieces`: su HTML.
    property var piece: ({})
    text: piece.html || ""
    wrapMode: TextEdit.Wrap
    readOnly: true
    selectByMouse: true
    textFormat: TextEdit.RichText
    font.pixelSize: Theme.fontChat
    color: Theme.text
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    // Un enlace del modelo se abre en el navegador. Solo los de la web y
    // el correo: nada que abra ficheros o programas del equipo.
    onLinkActivated: link => {
        if (/^(https?|mailto):/i.test(link))
            Qt.openUrlExternally(link)
    }
    HoverHandler {
        cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor
    }
    ToolTip.text: hoveredLink
    ToolTip.visible: hoveredLink !== ""
    ToolTip.delay: 600
}
