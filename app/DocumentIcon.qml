import QtQuick
import QtQuick.Shapes

// Una hoja con la esquina doblada y unas líneas de texto: el modelo está
// con un documento.
Shape {
    id: page
    property color tone: Theme.textMuted
    width: 14
    height: 14
    preferredRendererType: Shape.CurveRenderer
    ShapePath {
        strokeColor: page.tone
        strokeWidth: 1.2
        fillColor: "transparent"
        joinStyle: ShapePath.RoundJoin
        startX: 2.5
        startY: 1
        PathLine { x: 8.5; y: 1 }
        PathLine { x: 11.5; y: 4 }
        PathLine { x: 11.5; y: 13 }
        PathLine { x: 2.5; y: 13 }
        PathLine { x: 2.5; y: 1 }
    }
    ShapePath {
        strokeColor: page.tone
        strokeWidth: 1.2
        fillColor: "transparent"
        joinStyle: ShapePath.RoundJoin
        startX: 8.5
        startY: 1
        PathLine { x: 8.5; y: 4 }
        PathLine { x: 11.5; y: 4 }
    }
    ShapePath {
        strokeColor: page.tone
        strokeWidth: 1.1
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        startX: 4.6
        startY: 7
        PathLine { x: 9.4; y: 7 }
        PathMove { x: 4.6; y: 9.3 }
        PathLine { x: 9.4; y: 9.3 }
        PathMove { x: 4.6; y: 11.4 }
        PathLine { x: 7.6; y: 11.4 }
    }
}
