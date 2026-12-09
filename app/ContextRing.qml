import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import HexCore.Backend

// Cuánto contexto lleva usado la conversación, en un rosco pequeño. Al pasar
// el ratón dice lo usado, el máximo y cuántas veces se ha recortado la
// conversación para caber. Pasado el 90 % se pone del color de peligro.
Item {
    id: ring
    objectName: "contextGauge"
    required property ChatSession chat
    readonly property real used: chat.contextLength > 0 ? Math.min(1, chat.contextUsed / chat.contextLength) : 0
    readonly property bool hovered: hover.hovered
    // Lo que dice el aviso.
    readonly property string tip: {
        const locale = Qt.locale()
        let text = qsTr("Context: %1 of %2 tokens (%3 %)")
            .arg(Number(chat.contextUsed).toLocaleString(locale, "f", 0))
            .arg(Number(chat.contextLength).toLocaleString(locale, "f", 0))
            .arg(Math.round(used * 100))
        if (chat.compactions > 0)
            text += "\n" + qsTr("Trimmed to fit: %1 times").arg(chat.compactions)
        return text
    }

    implicitWidth: 18
    implicitHeight: 18
    Accessible.name: tip

    HoverHandler { id: hover }
    ToolTip.visible: hover.hovered
    ToolTip.delay: 200
    ToolTip.text: tip

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Theme.surfaceHover
            strokeWidth: 2.6
            fillColor: "transparent"
            PathAngleArc { centerX: 9; centerY: 9; radiusX: 7.4; radiusY: 7.4; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: ring.used > 0.9 ? Theme.danger : Theme.accent
            strokeWidth: 2.6
            capStyle: ShapePath.RoundCap
            fillColor: "transparent"
            PathAngleArc {
                centerX: 9; centerY: 9; radiusX: 7.4; radiusY: 7.4
                startAngle: -90
                sweepAngle: 360 * ring.used
            }
        }
    }
}
