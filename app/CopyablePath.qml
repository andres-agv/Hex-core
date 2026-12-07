import QtQuick

// Una ruta que se puede seleccionar y copiar.
TextEdit {
    readOnly: true
    selectByMouse: true
    wrapMode: TextEdit.WrapAnywhere
    color: Theme.textMuted
    font.pixelSize: Theme.fontSettings
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
}
