import QtQuick
import QtQuick.Controls

// El botón de la interfaz. `kind`: "plain" (con fondo), "quiet" (sin fondo, para
// filas y barras) o "accent" (la acción principal). `checked` lo marca como la
// opción elegida de un grupo. `hint` es el texto de ayuda al pasar por encima, y
// lo que dice el botón cuando solo enseña un signo.
Button {
    id: control
    property string kind: "plain"
    property string hint: ""
    property int align: Text.AlignHCenter
    // El fondo de "plain" (y de "quiet" elegido): dentro de una tarjeta va uno más claro.
    property color fill: Theme.surface
    property color fillHover: Theme.surfaceHover
    // El color del texto de "quiet" en reposo.
    property color quietText: Theme.textSoft
    // Las esquinas y el borde del fondo (los ajustes lo usan en píldora y con raya).
    property real cornerRadius: Theme.radius
    property color edge: "transparent"

    flat: true
    padding: 7
    leftPadding: 11
    rightPadding: 11
    font.pixelSize: Theme.fontSize
    Accessible.name: hint !== "" ? hint : text
    ToolTip.text: hint
    ToolTip.visible: hint !== "" && hovered
    ToolTip.delay: 600

    contentItem: Text {
        text: control.text
        font: control.font
        elide: Text.ElideRight
        horizontalAlignment: control.align
        verticalAlignment: Text.AlignVCenter
        color: !control.enabled ? Theme.textDim
             : control.kind === "accent" ? Theme.accentText
             : control.checked ? Theme.accent
             : control.kind === "quiet" && !control.hovered ? control.quietText
             : Theme.text
    }
    background: Rectangle {
        radius: control.cornerRadius
        border.width: control.kind === "plain" ? 1 : 0
        border.color: control.edge
        color: control.kind === "accent"
               ? (!control.enabled ? Theme.surface : control.hovered ? Theme.accentHover : Theme.accent)
               : control.kind === "quiet"
                 ? (control.hovered && control.enabled || control.checked ? control.fill : "transparent")
                 : (control.hovered && control.enabled ? control.fillHover : control.fill)
    }
}
