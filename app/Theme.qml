pragma Singleton
import QtQuick

// Los colores y medidas de la interfaz, en un solo sitio. Las pantallas no
// escriben colores sueltos: los piden aquí.
//
// Hay varios temas (`palettes`); `name` dice cuál se usa y lo pone la ventana
// según los ajustes. Cambiarlo repinta todo al momento.
QtObject {
    id: theme

    property string name: "graphite"
    // El color de acento, aparte del tema: cualquiera va con cualquier tema.
    property string accentName: "mint"

    // Cada tema, con los mismos nombres. Planos, del más hondo al más alto;
    // texto, de más a menos presente; el acento, lo de la persona y la acción
    // principal.
    readonly property var palettes: ({
        graphite: {
            light: false,
            sidebar: "#111214", window: "#17181b", surface: "#22242a", surfaceHover: "#2b2e35",
            hairline: "#24262b", codeBackground: "#0f1012",
            card: "#1d1f23", control: "#292b31", controlHover: "#32353c",
            text: "#e6e6e3", textSoft: "#a9aaa6", textMuted: "#8b8c88", textDim: "#6f706c",
            danger: "#e58a7a"
        },
        black: {
            light: false,
            sidebar: "#050505", window: "#0b0b0b", surface: "#171717", surfaceHover: "#222222",
            hairline: "#1c1c1c", codeBackground: "#000000",
            card: "#131313", control: "#212121", controlHover: "#2b2b2b",
            text: "#ececec", textSoft: "#a8a8a8", textMuted: "#8a8a8a", textDim: "#6a6a6a",
            danger: "#e58a7a"
        },
        light: {
            light: true,
            sidebar: "#efefed", window: "#fafaf9", surface: "#e4e4e0", surfaceHover: "#dadad6",
            hairline: "#dcdcd8", codeBackground: "#f0f0ee",
            card: "#ffffff", control: "#ececea", controlHover: "#e1e1de",
            text: "#141517", textSoft: "#3a3b3f", textMuted: "#55565b", textDim: "#77787d",
            danger: "#c2513f"
        }
    })
    readonly property var current: palettes[name] || palettes.graphite

    // Los temas y los acentos que se pueden elegir, con su nombre: lo que
    // enseñan Ajustes › Interfaz y la bienvenida. Uno nuevo es su entrada
    // aquí, sus colores en `palettes` o `accents`, su id en `Settings` y lo
    // mismo en la página del móvil (phone-agent.js).
    readonly property var themeChoices: [
        { id: "graphite", name: qsTranslate("InterfacePage", "Graphite") },
        { id: "black", name: qsTranslate("InterfacePage", "Black") },
        { id: "light", name: qsTranslate("InterfacePage", "Light", "theme") }
    ]
    readonly property var accentChoices: [
        { id: "mint", name: qsTranslate("InterfacePage", "Mint") },
        { id: "blue", name: qsTranslate("InterfacePage", "Blue") },
        { id: "violet", name: qsTranslate("InterfacePage", "Violet") },
        { id: "amber", name: qsTranslate("InterfacePage", "Amber") },
        { id: "rose", name: qsTranslate("InterfacePage", "Rose") },
        { id: "neutral", name: qsTranslate("InterfacePage", "Neutral", "accent") }
    ]

    // Cada acento en dos tonos: el claro para los temas oscuros y el hondo para
    // el tema claro, que sobre blanco el claro no se lee. `text` es la letra
    // que va encima del acento (el botón de enviar).
    readonly property var accents: ({
        mint: {
            dark: { accent: "#7fd1b9", hover: "#93dcc6", text: "#0f2b24" },
            light: { accent: "#1f8f72", hover: "#187a61", text: "#ffffff" }
        },
        blue: {
            dark: { accent: "#8ab4f0", hover: "#a0c3f4", text: "#0f1f38" },
            light: { accent: "#2f6fd0", hover: "#275db0", text: "#ffffff" }
        },
        violet: {
            dark: { accent: "#b9a3ec", hover: "#c7b5f0", text: "#241a3d" },
            light: { accent: "#7350c8", hover: "#6142ad", text: "#ffffff" }
        },
        amber: {
            dark: { accent: "#e6b86a", hover: "#edc785", text: "#33240a" },
            light: { accent: "#a86a0a", hover: "#8f5a08", text: "#ffffff" }
        },
        rose: {
            dark: { accent: "#ec9ab4", hover: "#f1aec3", text: "#3a1522" },
            light: { accent: "#c03a68", hover: "#a63058", text: "#ffffff" }
        },
        neutral: {
            dark: { accent: "#d4d4d0", hover: "#e4e4e0", text: "#1a1a1a" },
            light: { accent: "#3d3e41", hover: "#2a2b2d", text: "#ffffff" }
        }
    })
    // El acento `accentId` como se ve en el tema `themeId` (para las miniaturas).
    function accentIn(themeId, accentId) {
        const palette = palettes[themeId] || palettes.graphite
        return (accents[accentId] || accents.mint)[palette.light ? "light" : "dark"].accent
    }
    readonly property var currentAccent: (accents[accentName] || accents.mint)[light ? "light" : "dark"]

    // Si el tema es claro: el código y los enlaces se colorean distinto.
    readonly property bool light: current.light

    readonly property color sidebar: current.sidebar
    readonly property color window: current.window
    readonly property color surface: current.surface
    readonly property color surfaceHover: current.surfaceHover
    readonly property color hairline: current.hairline
    // El fondo de los bloques de código: un poco más hondo que la ventana.
    readonly property color codeBackground: current.codeBackground
    // Las tarjetas de los ajustes, y los botones y campos que van dentro.
    readonly property color card: current.card
    readonly property color control: current.control
    readonly property color controlHover: current.controlHover

    readonly property color text: current.text
    readonly property color textSoft: current.textSoft
    readonly property color textMuted: current.textMuted
    readonly property color textDim: current.textDim

    readonly property color accent: currentAccent.accent
    readonly property color accentHover: currentAccent.hover
    readonly property color accentText: currentAccent.text
    readonly property color danger: current.danger

    readonly property int fontSize: 14
    readonly property int fontSmall: 12
    // Lo que se lee: la conversación y la caja de escritura; la lista de
    // conversaciones, un punto por debajo.
    readonly property int fontChat: 16
    readonly property int fontList: 15
    // Las explicaciones, botones y campos de los ajustes.
    readonly property int fontSettings: fontSmall + 1
    readonly property int radius: 8
    // El panel de la conversación y los ajustes: su separación del borde de
    // la ventana y de la barra lateral, y sus esquinas.
    readonly property int panelGap: 10
    readonly property int panelRadius: 16
    readonly property int sidebarWidth: 302
    // La conversación se lee en una columna, no a todo el ancho.
    readonly property int readingWidth: 820
    // Lo más que mide la columna de los ajustes.
    readonly property int settingsWidth: 880
    // Lo más que ocupa una imagen creada en el chat, de ancho y de alto:
    // una vertical no pasa de este alto. Entera, con el visor.
    readonly property int pictureBox: 512
}
