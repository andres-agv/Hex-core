pragma Singleton
import QtQuick

// Los colores y medidas de la interfaz, en un solo sitio. Las pantallas no
// escriben colores sueltos: los piden aquí.
QtObject {
    // Planos, del más hondo al más alto.
    readonly property color sidebar: "#111214"
    readonly property color window: "#17181b"
    readonly property color surface: "#22242a"
    readonly property color surfaceHover: "#2b2e35"
    readonly property color hairline: "#24262b"
    // El fondo de los bloques de código: un poco más hondo que la ventana.
    readonly property color codeBackground: "#0f1012"

    // Texto, de más a menos presente.
    readonly property color text: "#e6e6e3"
    readonly property color textSoft: "#a9aaa6"
    readonly property color textMuted: "#8b8c88"
    readonly property color textDim: "#6f706c"

    // El acento: lo de la persona y la acción principal.
    readonly property color accent: "#7fd1b9"
    readonly property color accentHover: "#93dcc6"
    readonly property color accentText: "#0f2b24"
    readonly property color danger: "#e58a7a"

    readonly property int fontSize: 14
    readonly property int fontSmall: 12
    readonly property int radius: 8
    readonly property int sidebarWidth: 302
    // La conversación se lee en una columna, no a todo el ancho.
    readonly property int readingWidth: 820
}
