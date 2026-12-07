import QtQuick
import QtQuick.Shapes

// El dibujo de pensar: un cerebro visto desde arriba, dos mitades festoneadas.
Item {
    id: brain
    property color tone: Theme.textMuted
    width: 18
    height: 18
    Shape {
        width: 24
        height: 24
        scale: brain.width / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: brain.tone
            strokeWidth: 2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: "M12 4 A2.9 2.9 0 0 0 7.3 5.5 A2.9 2.9 0 0 0 4.4 9.5 A2.9 2.9 0 0 0 4.4 14.5"
                      + " A2.9 2.9 0 0 0 7.3 18.5 A2.9 2.9 0 0 0 12 20"
                      + " A2.9 2.9 0 0 0 16.7 18.5 A2.9 2.9 0 0 0 19.6 14.5 A2.9 2.9 0 0 0 19.6 9.5"
                      + " A2.9 2.9 0 0 0 16.7 5.5 A2.9 2.9 0 0 0 12 4 V20"
                      + " M9.9 9.2 L12 10.8 L14.1 9.2 M9.9 14.2 L12 15.8 L14.1 14.2"
            }
        }
    }
}
