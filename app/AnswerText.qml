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
    // Un enlace se abre donde digan las acciones de la ventana.
    required property FileActions fileActions
    onLinkActivated: link => fileActions.openLink(link)
    // Al copiar un trozo, sin los espacios sin ancho que parten las rutas de
    // las tablas: pegados en otro sitio, la ruta no valdría.
    Keys.onPressed: event => {
        if (event.matches(StandardKey.Copy) && selectedText !== "") {
            Markdown.copy(selectedText.replace(/[\u2028\u2029\n]\u200b(?=[\u2028\u2029\n]|$)/g, "").replace(/\u200b/g, "").replace(/[\u2028\u2029]/g, "\n"))
            event.accepted = true
        }
    }
    HoverHandler {
        cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor
    }
    ToolTip.text: hoveredLink
    ToolTip.visible: hoveredLink !== ""
    ToolTip.delay: 600
}
