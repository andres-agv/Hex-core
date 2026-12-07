import QtQuick
import QtQuick.Shapes

// El dibujo de la búsqueda en la web: un globo.
Shape {
    id: globe
    property color tone: Theme.textMuted
    width: 14
    height: 14
    preferredRendererType: Shape.CurveRenderer
    ShapePath {
        strokeColor: globe.tone
        strokeWidth: 1.2
        fillColor: "transparent"
        PathAngleArc { centerX: 7; centerY: 7; radiusX: 6; radiusY: 6; startAngle: 0; sweepAngle: 360 }
    }
    ShapePath {
        strokeColor: globe.tone
        strokeWidth: 1.2
        fillColor: "transparent"
        PathAngleArc { centerX: 7; centerY: 7; radiusX: 2.6; radiusY: 6; startAngle: 0; sweepAngle: 360 }
    }
    ShapePath {
        strokeColor: globe.tone
        strokeWidth: 1.2
        fillColor: "transparent"
        startX: 1
        startY: 7
        PathLine { x: 13; y: 7 }
    }
}
