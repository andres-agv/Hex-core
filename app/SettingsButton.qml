import QtQuick

// Un botón de los ajustes: una píldora con una raya fina.
HxButton {
    font.pixelSize: Theme.fontSettings
    padding: 7
    leftPadding: 15
    rightPadding: 15
    cornerRadius: height / 2
    edge: Theme.hairline
    fill: Theme.control
    fillHover: Theme.controlHover
}
