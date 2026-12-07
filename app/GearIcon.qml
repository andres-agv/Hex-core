import QtQuick
import QtQuick.Shapes

// Un engranaje de ocho dientes con su agujero: los ajustes.
Shape {
    id: gear
    property color tone: Theme.textSoft
    width: 16
    height: 16
    preferredRendererType: Shape.CurveRenderer
    ShapePath {
        strokeColor: gear.tone
        strokeWidth: 1.3
        fillColor: "transparent"
        joinStyle: ShapePath.RoundJoin
        PathPolyline {
            path: {
                const teeth = 8, outer = 7.3, inner = 5.4, c = 8
                const step = 2 * Math.PI / teeth
                // Cada diente: sube, va por fuera y baja; entre dientes, por dentro.
                const angles = [[-0.30, inner], [-0.17, outer], [0.17, outer], [0.30, inner]]
                let points = []
                for (let i = 0; i < teeth; ++i)
                    for (const [f, r] of angles) {
                        const a = (i + f) * step
                        points.push(Qt.point(c + r * Math.cos(a), c + r * Math.sin(a)))
                    }
                points.push(points[0])
                return points
            }
        }
    }
    ShapePath {
        strokeColor: gear.tone
        strokeWidth: 1.3
        fillColor: "transparent"
        PathAngleArc { centerX: 8; centerY: 8; radiusX: 2.3; radiusY: 2.3; startAngle: 0; sweepAngle: 360 }
    }
}
