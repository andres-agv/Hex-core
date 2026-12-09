import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

// La mitad izquierda de los pasos de la bienvenida: un panel cortado en ángulo
// con la historia de Héctor, un capítulo por paso (qué es el motor, cómo se
// hizo, el recorrido de un modelo hasta Hex y lo que ya sabe hacer), y el número
// del paso en grande, casi transparente, al fondo.
Item {
    id: story
    property int step: 0

    // El texto de cada paso. Los nombres propios van sin traducir.
    readonly property var chapters: [
        {
            kicker: qsTr("01 · Héctor Engine"),
            title: qsTr("Local inference. No artificial limits."),
            paragraphs: [
                qsTr("An inference engine written from scratch in C++ and CUDA, with its own format and technology."),
                qsTr("It runs language models, MoE architectures, vision and diffusion right on your hardware, using the GPU, RAM and storage to bring large models even to machines with 8 GB of VRAM."),
                qsTr("No reliance on cloud services. Your conversations are never sent to external servers."),
                qsTr("Héctor is the engine. Hex is the interface. Your computer is at the centre of it all.")
            ]
        },
        {
            kicker: qsTr("02 · How it was built"),
            title: qsTr("Made to fit your card"),
            paragraphs: [
                qsTr("Models don't arrive as they are: our own converter turns them into HNF, Héctor's format, with their template and tokenizer inside."),
                qsTr("Each model comes in several sizes (hq8, hq5, hq4) so it fits your card's memory without losing more than it must.")
            ]
        },
        {
            kicker: qsTr("03 · The journey"),
            title: qsTr("From the original model to this window"),
            route: [
                [qsTr("Converter"), qsTr("converts and quantizes it")],
                [".hnf", qsTr("one file with everything the model needs")],
                [qsTr("Héctor engine"), qsTr("loads it on your card and generates")],
                ["Hex", qsTr("talks, searches, creates and remembers")]
            ]
        },
        {
            kicker: qsTr("04 · The pieces"),
            title: qsTr("What it can already do"),
            pieces: [qsTr("Chat with vision"), qsTr("Web search"), qsTr("PDF and Word documents"),
                     qsTr("Images"), qsTr("Memory"), qsTr("Reasoning")],
            soon: [qsTr("Agent mode"), qsTr("MCP plugins"), qsTr("From your phone")]
        }
    ]
    readonly property var chapter: chapters[Math.max(0, Math.min(3, step))]

    clip: true

    // El panel, cortado en ángulo: arriba entero, abajo hasta el 78 %.
    Shape {
        anchors.fill: parent
        ShapePath {
            fillColor: Theme.sidebar
            strokeColor: "transparent"
            startX: 0; startY: 0
            PathLine { x: story.width; y: 0 }
            PathLine { x: story.width * 0.78; y: story.height }
            PathLine { x: 0; y: story.height }
            PathLine { x: 0; y: 0 }
        }
    }

    Label {
        x: 30
        y: story.height - 220
        text: "0" + (story.step + 1)
        font.pixelSize: 260
        font.weight: Font.ExtraBold
        color: Theme.text
        opacity: 0.035
    }

    ColumnLayout {
        id: page
        objectName: "welcomeStory"
        x: 48
        y: 54
        // Que el texto no cruce el corte: a la altura del texto el panel aún es ancho.
        width: Math.min(380, story.width * 0.78 - 48 - 40)
        spacing: 0

        // Cada cambio de paso entra desde la izquierda.
        property real shift: 0
        transform: Translate { x: page.shift }
        Connections {
            target: story
            function onStepChanged() { enter.restart() }
        }
        ParallelAnimation {
            id: enter
            NumberAnimation { target: page; property: "opacity"; from: 0; to: 1; duration: 550; easing.type: Easing.OutCubic }
            NumberAnimation { target: page; property: "shift"; from: -30; to: 0; duration: 550; easing.type: Easing.OutCubic }
        }

        Label {
            text: story.chapter.kicker.toLocaleUpperCase()
            font.pixelSize: 11
            font.weight: Font.Bold
            font.letterSpacing: 2
            color: Theme.accent
        }
        Label {
            objectName: "welcomeStoryTitle"
            Layout.fillWidth: true
            Layout.topMargin: 12
            Layout.bottomMargin: 16
            text: story.chapter.title
            wrapMode: Text.WordWrap
            font.pixelSize: 30
            font.weight: Font.DemiBold
            lineHeight: 0.95
            color: Theme.text
        }
        Repeater {
            model: story.chapter.paragraphs || []
            Label {
                required property string modelData
                Layout.fillWidth: true
                Layout.bottomMargin: 12
                text: modelData
                wrapMode: Text.WordWrap
                font.pixelSize: 14
                lineHeight: 1.15
                color: Theme.textSoft
            }
        }
        // En el primer paso, dónde está el código de los dos.
        Row {
            visible: story.step === 0
            Layout.topMargin: 6
            spacing: 18
            Repeater {
                model: [
                    { id: "Hector", name: qsTr("Héctor on GitHub"), url: "https://github.com/andres-agv/Hector-engine-v1.1" },
                    { id: "Hex", name: qsTr("Hex on GitHub"), url: "https://github.com/andres-agv/Hex-core" }
                ]
                Label {
                    required property var modelData
                    objectName: "welcomeRepo" + modelData.id
                    text: modelData.name + "  ↗"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    font.underline: repoArea.containsMouse
                    color: Theme.accent
                    ToolTip.text: modelData.url
                    ToolTip.visible: repoArea.containsMouse
                    ToolTip.delay: 500
                    MouseArea {
                        id: repoArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Qt.openUrlExternally(modelData.url)
                    }
                }
            }
        }
        // El recorrido: paradas unidas por una raya del acento.
        Repeater {
            model: story.chapter.route || []
            RowLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                spacing: 12
                Item {
                    Layout.preferredWidth: 12
                    Layout.fillHeight: true
                    Rectangle {
                        visible: index > 0
                        x: 5
                        y: 0
                        width: 2
                        height: 6
                        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.4)
                    }
                    Rectangle {
                        y: 7
                        width: 12
                        height: 12
                        radius: 6
                        color: index === 3 ? Theme.accent : Theme.sidebar
                        border.width: 2
                        border.color: Theme.accent
                    }
                    Rectangle {
                        visible: index < 3
                        x: 5
                        y: 19
                        width: 2
                        height: parent.height - 19
                        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.4)
                    }
                }
                Column {
                    Layout.fillWidth: true
                    topPadding: 4
                    bottomPadding: 12
                    Label {
                        text: modelData[0]
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Label {
                        width: parent.width
                        text: modelData[1]
                        wrapMode: Text.WordWrap
                        font.pixelSize: 13
                        color: Theme.textMuted
                    }
                }
            }
        }
        // Las piezas: un punto del acento las que hay, uno hueco las que vienen.
        GridLayout {
            visible: !!story.chapter.pieces
            Layout.fillWidth: true
            Layout.topMargin: 4
            columns: 2
            rowSpacing: 8
            columnSpacing: 14
            Repeater {
                model: (story.chapter.pieces || []).map(p => ({ name: p, soon: false }))
                    .concat((story.chapter.soon || []).map(p => ({ name: p, soon: true })))
                RowLayout {
                    required property var modelData
                    Layout.preferredWidth: (page.width - 14) / 2
                    spacing: 8
                    Rectangle {
                        Layout.preferredWidth: 7
                        Layout.preferredHeight: 7
                        radius: 3.5
                        color: modelData.soon ? "transparent" : Theme.accent
                        border.width: modelData.soon ? 1.5 : 0
                        border.color: Theme.textDim
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.name
                        wrapMode: Text.WordWrap
                        font.pixelSize: 13
                        color: modelData.soon ? Theme.textDim : Theme.textSoft
                    }
                }
            }
        }
    }
}
