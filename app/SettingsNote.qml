import QtQuick
import QtQuick.Controls

// Un texto de aclaración en los ajustes, más pequeño y apagado.
Label {
    font.pixelSize: Theme.fontSettings
    color: Theme.textDim
    wrapMode: Text.Wrap
}
