import QtQuick
import QtQuick.Shapes

// El cielo de la tarjeta del tiempo, a color: cada dibujo son capas
// [trazo, relleno, color de línea] sobre una rejilla de 24, las mismas que la
// página del móvil (core/remote/phone-cards.js).
Item {
    id: icon
    property string name: "cloudy"
    property real size: 64

    readonly property var art: ({
        "clear": [["M7.4 12a4.6 4.6 0 1 0 9.2 0a4.6 4.6 0 1 0 -9.2 0Z", "#F4B740", ""], ["M12 2.2v2 M12 19.8v2 M5.07 5.07l1.41 1.41 M17.52 17.52l1.41 1.41 M2.2 12h2 M19.8 12h2 M5.07 18.93l1.41-1.41 M17.52 6.48l1.41-1.41", "", "#F4B740"]],
        "night": [["M20 14.5A8.5 8.5 0 1 1 9.5 4a6.6 6.6 0 0 0 10.5 10.5Z", "#C5CCF2", ""]],
        "partly": [["M5.5 8.5a4 4 0 1 0 8 0a4 4 0 1 0 -8 0Z", "#F4B740", ""], ["M9.5 1.3v1.6 M2.3 8.5h1.6 M4.4 3.4l1.13 1.13 M14.6 3.4l-1.13 1.13", "", "#F4B740"], ["M8.5 20.5h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 8.6 11.6A4.5 4.5 0 0 0 8.5 20.5Z", "#CBD5E1", ""]],
        "cloudy": [["M11 14h8a3 3 0 0 0 .4-5.97A4.2 4.2 0 0 0 11.1 7.3A3.4 3.4 0 0 0 11 14Z", "#94A3B8", ""], ["M5.5 19.5h9.5a3.7 3.7 0 0 0 .5-7.36A5 5 0 0 0 5.6 11.3A4.1 4.1 0 0 0 5.5 19.5Z", "#CBD5E1", ""]],
        "fog": [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M5 17.5h14 M8 21h8", "", "#AAB4C0"]],
        "drizzle": [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M9 17.5v1.5 M12 19v1.5 M15 17.5v1.5", "", "#5AA9E6"]],
        "rain": [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M9.2 17l-1.2 4 M13 17l-1.2 4 M16.8 17l-1.2 4", "", "#5AA9E6"]],
        "snow": [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#CBD5E1", ""], ["M8.5 18h.01 M12 20.5h.01 M15.5 18h.01 M10.2 22h.01 M13.8 22h.01", "", "#A9D8F2"]],
        "storm": [["M7 14h10a4 4 0 0 0 .6-7.96A5.5 5.5 0 0 0 7.1 5.1A4.5 4.5 0 0 0 7 14Z", "#94A3B8", ""], ["M13 14.5l-3.5 4.5h2.6l-1.3 3.5 4.2-5h-2.7l1.7-3Z", "#F4B740", ""]]
    })

    implicitWidth: size
    implicitHeight: size

    Repeater {
        model: icon.art[icon.name] || icon.art.cloudy
        Shape {
            required property var modelData
            width: 24
            height: 24
            scale: icon.size / 24
            transformOrigin: Item.TopLeft
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: modelData[2] || "transparent"
                strokeWidth: 1.6
                fillColor: modelData[1] || "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: modelData[0] }
            }
        }
    }
}
