import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Shapes

// La intro de la bienvenida: Héctor (el caballo de su logo) llega rodando, de
// una coz tumba el lateral del PC y se mete dentro; al PC le salen ojos, mira
// a un lado y a otro, baja un .hnf por unas rayas y el PC se queda en el logo
// de Hex, que saluda.
//
// Todo sale de un solo reloj, `time` (segundos): cada pieza calcula dónde está
// con `keys`, así que «Saltar» es poner el reloj al final y las pruebas pueden
// mirar cualquier instante. Los dibujos van en blanco y negro con los colores
// del tema (`ink` el del texto, `paper` el del fondo), así el tema claro los
// invierte solo. Las medidas son las de la maqueta (1100 × 666) y la escena se
// escala para caber.
Item {
    id: intro
    signal startRequested()

    readonly property real end: 11.1
    property real time: 0
    readonly property bool done: time >= end
    readonly property color ink: Theme.text
    readonly property color paper: Theme.window

    function play() {
        clock.stop()
        time = 0
        clock.start()
    }
    function skip() {
        clock.stop()
        time = end
    }

    NumberAnimation on time {
        id: clock
        running: false
        from: 0
        to: intro.end
        duration: intro.end * 1000
    }

    // Interpola entre fotogramas [[segundo, valor], …]; antes del primero vale el
    // primero y después del último, el último. `curve`: "inOut" (suave) o "linear".
    function keys(frames, curve) {
        const t = time
        if (t <= frames[0][0])
            return frames[0][1]
        for (let i = 1; i < frames.length; ++i) {
            if (t <= frames[i][0]) {
                const a = frames[i - 1], b = frames[i]
                let x = (t - a[0]) / Math.max(0.0001, b[0] - a[0])
                if (curve !== "linear")
                    x = x < 0.5 ? 2 * x * x : 1 - Math.pow(-2 * x + 2, 2) / 2
                return a[1] + (b[1] - a[1]) * x
            }
        }
        return frames[frames.length - 1][1]
    }
    // Un vaivén que solo dura entre `from` y `to`.
    function bob(from, to, period, amount) {
        if (time < from || time > to)
            return 0
        return -amount * Math.abs(Math.sin((time - from) * Math.PI / period))
    }

    // ---- La escena dibujada ----
    Item {
        id: stage
        width: 1100
        height: 666
        anchors.centerIn: parent
        scale: Math.min(intro.width / width, intro.height / height)

        // El suelo.
        Rectangle {
            x: 120
            y: 489
            width: 880
            height: 2
            radius: 1
            color: intro.ink
            opacity: 0.35 * intro.keys([[9.2, 1], [9.8, 0]])
        }

        // Las rayas por las que baja el .hnf.
        Repeater {
            model: [650, 690, 730]
            Shape {
                required property int modelData
                opacity: intro.keys([[7.0, 0], [7.3, 1], [8.8, 1], [9.2, 0]])
                ShapePath {
                    strokeColor: intro.ink
                    strokeWidth: 3
                    capStyle: ShapePath.RoundCap
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [4, 4]
                    dashOffset: -intro.keys([[7.0, 0], [8.6, 80]], "linear")
                    fillColor: "transparent"
                    startX: modelData
                    startY: -10
                    PathLine { x: modelData; y: 205 }
                }
            }
        }

        // ---- El PC: frente macizo, lateral que se cae y ojos ----
        Item {
            id: pc
            objectName: "welcomePc"
            anchors.fill: parent
            opacity: intro.keys([[9.1, 1], [9.8, 0]])
            transform: [
                Translate { x: intro.time < 3.3 ? intro.keys([[2.85, 0], [2.95, 6], [3.05, -4], [3.15, 2], [3.23, 0]]) : 0 },
                Scale {
                    origin.x: 657
                    origin.y: 360
                    xScale: intro.keys([[9.1, 1], [9.8, 0.35]])
                    yScale: xScale
                },
                Translate {
                    x: intro.keys([[9.1, 0], [9.8, -110]])
                    y: intro.keys([[9.1, 0], [9.8, -30]])
                }
            ]

            Rectangle {
                x: 560
                y: 484
                width: 200
                height: 12
                radius: 6
                color: intro.ink
                opacity: 0.06
            }
            // Dentro de la caja: se ve al abrir el lateral.
            Shape {
                ShapePath {
                    fillColor: intro.paper
                    strokeColor: intro.ink
                    strokeWidth: 4
                    joinStyle: ShapePath.RoundJoin
                    startX: 555; startY: 238
                    PathLine { x: 610; y: 220 }
                    PathLine { x: 610; y: 470 }
                    PathLine { x: 555; y: 452 }
                    PathLine { x: 555; y: 238 }
                }
            }
            Item {
                opacity: intro.keys([[3.0, 0], [3.3, 1], [4.5, 1], [4.7, 0]])
                Repeater {
                    model: [[300, 40, 1], [350, 8, 0.7], [364, 8, 0.5]]
                    Rectangle {
                        required property var modelData
                        x: 566
                        y: modelData[0]
                        width: 34
                        height: modelData[1]
                        radius: 2
                        color: intro.ink
                        opacity: modelData[2]
                    }
                }
            }
            // El frente, con su respiración de «¿qué pasa?».
            Item {
                id: front
                x: 610
                y: 220
                width: 150
                height: 250
                transformOrigin: Item.Bottom
                rotation: intro.keys([[5.5, 0], [5.8, -1.5], [6.1, 1.5], [6.4, 0]])
                Rectangle {
                    anchors.fill: parent
                    radius: 10
                    color: intro.ink
                    border.width: 4
                    border.color: intro.paper
                }
                Repeater {
                    model: [198, 212]
                    Rectangle {
                        required property int modelData
                        x: 16
                        y: modelData
                        width: 118
                        height: 7
                        radius: 3
                        color: intro.paper
                    }
                }
                Rectangle {
                    x: 124
                    y: 16
                    width: 12
                    height: 12
                    radius: 6
                    color: intro.paper
                }
                // Los ojos: salen de golpe, parpadean dos veces, miran a un lado y
                // a otro, parpadean otra vez y miran arriba, por donde llega el .hnf.
                Repeater {
                    model: [32, 84]
                    Rectangle {
                        required property int modelData
                        objectName: "welcomeEye"
                        x: modelData
                        y: 60
                        width: 36
                        height: 40
                        radius: 18
                        color: intro.ink
                        border.width: 5
                        border.color: intro.paper
                        transformOrigin: Item.Center
                        transform: Scale {
                            origin.x: 18
                            origin.y: 20
                            yScale: intro.time < 5.0 ? 0
                                  : intro.keys([[5.0, 0], [5.06, 1], [5.27, 1], [5.32, 0.08], [5.38, 1],
                                                [5.49, 1], [5.55, 0.08], [5.61, 1], [6.6, 1], [6.65, 0.08], [6.71, 1]], "linear")
                        }
                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            color: intro.paper
                            x: 13 + intro.keys([[5.68, 0], [5.84, -6], [6.03, -6], [6.18, 6], [6.41, 6], [6.52, 0], [6.8, 0]])
                            y: 15 + intro.keys([[5.68, 0], [5.84, 1], [6.41, 1], [6.52, 0], [6.8, -6]])
                        }
                    }
                }
                // El destello cuando entra el .hnf.
                Rectangle {
                    anchors.fill: parent
                    radius: 10
                    color: intro.paper
                    opacity: intro.keys([[8.7, 0], [9.0, 0.85], [9.3, 0]])
                }
            }
            // El lateral, que cae de la coz y vuelve a su sitio.
            Item {
                x: 555
                y: 220
                width: 55
                height: 250
                transform: Rotation {
                    origin.x: 0
                    origin.y: 250
                    angle: intro.keys([[2.9, 0], [3.42, -78], [4.45, -78], [4.9, 0]])
                }
                Shape {
                    ShapePath {
                        fillColor: intro.ink
                        strokeColor: intro.paper
                        strokeWidth: 4
                        joinStyle: ShapePath.RoundJoin
                        startX: 0; startY: 18
                        PathLine { x: 55; y: 0 }
                        PathLine { x: 55; y: 250 }
                        PathLine { x: 0; y: 232 }
                        PathLine { x: 0; y: 18 }
                    }
                    // Las tres rejillas.
                    ShapePath {
                        strokeColor: intro.paper
                        strokeWidth: 6
                        capStyle: ShapePath.RoundCap
                        fillColor: "transparent"
                        startX: 11; startY: 50
                        PathLine { x: 45; y: 39 }
                        PathMove { x: 11; y: 66 }
                        PathLine { x: 45; y: 55 }
                        PathMove { x: 11; y: 82 }
                        PathLine { x: 45; y: 71 }
                    }
                }
            }
        }

        // ---- El .hnf que baja ----
        Item {
            x: 654
            y: -120 + intro.keys([[7.3, 0], [7.75, 120], [8.6, 300], [8.8, 340]])
            width: 72
            height: 90
            opacity: intro.keys([[7.3, 0], [7.75, 1], [8.6, 1], [8.8, 0]])
            scale: intro.keys([[8.6, 1], [8.8, 0.6]])
            Shape {
                ShapePath {
                    fillColor: intro.ink
                    strokeColor: intro.paper
                    strokeWidth: 3
                    startX: 6; startY: 0
                    PathLine { x: 52; y: 0 }
                    PathLine { x: 72; y: 20 }
                    PathLine { x: 72; y: 84 }
                    PathLine { x: 66; y: 90 }
                    PathLine { x: 6; y: 90 }
                    PathLine { x: 0; y: 84 }
                    PathLine { x: 0; y: 6 }
                    PathLine { x: 6; y: 0 }
                }
                ShapePath {
                    fillColor: "transparent"
                    strokeColor: intro.paper
                    strokeWidth: 3
                    startX: 52; startY: 0
                    PathLine { x: 52; y: 20 }
                    PathLine { x: 72; y: 20 }
                }
            }
            Text {
                x: 0
                y: 46
                width: 72
                horizontalAlignment: Text.AlignHCenter
                text: ".hnf"
                font.family: "Consolas"
                font.bold: true
                font.pixelSize: 16
                color: intro.paper
            }
        }

        // ---- Héctor ----
        Item {
            id: horse
            objectName: "welcomeHorse"
            x: 10 + (intro.time < 2.4 ? intro.keys([[0, -300], [2.4, 300]])
                    : intro.time < 3.1 ? intro.keys([[2.4, 300], [2.63, 270], [2.87, 326], [3.1, 318]])
                    : intro.keys([[3.6, 318], [3.96, 326], [4.4, 345]]))
            y: 220 + intro.bob(0, 2.4, 0.3, 6)
            width: 257
            height: 276
            rotation: intro.keys([[2.4, 0], [2.63, -4], [2.87, 2], [3.1, 0]])
            opacity: intro.keys([[3.96, 1], [4.4, 0]])
            transform: Scale {
                origin.x: 236
                origin.y: 152
                xScale: intro.keys([[3.6, 1], [3.96, 0.55], [4.4, 0.08]])
                yScale: xScale
            }
            Image {
                id: horseImage
                anchors.fill: parent
                source: "assets/hector-caballo.png"
                sourceSize.width: 612
                sourceSize.height: 658
                smooth: true
                mipmap: true
                visible: false
            }
            // El caballo es blanco sobre transparente: se pinta del color del texto.
            MultiEffect {
                anchors.fill: horseImage
                source: horseImage
                colorization: 1
                colorizationColor: intro.ink
            }
        }
    }

    // ---- El saludo: el logo de Hex con su halo, como en la pantalla de inicio ----
    Column {
        anchors.centerIn: parent
        spacing: 14
        Rectangle {
            id: logo
            objectName: "welcomeLogo"
            anchors.horizontalCenter: parent.horizontalCenter
            width: 116
            height: 116
            radius: 58
            color: Theme.surface
            border.width: 10
            border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.10)
            opacity: intro.keys([[9.5, 0], [10.06, 1]])
            scale: intro.keys([[9.5, 0.4], [10.06, 1.06], [10.3, 1]])
            rotation: intro.keys([[9.5, -40], [10.06, 4], [10.3, 0]])
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: Theme.accent
                shadowOpacity: 0.3
                shadowBlur: 1.0
                shadowHorizontalOffset: 0
                shadowVerticalOffset: 0
            }
            Image {
                id: logoImage
                anchors.centerIn: parent
                width: 66
                height: 66
                source: "assets/hex-logo.png"
                sourceSize.width: 132
                sourceSize.height: 132
                smooth: true
                mipmap: true
                visible: false
            }
            MultiEffect {
                anchors.fill: logoImage
                source: logoImage
                colorization: 1
                colorizationColor: Theme.text
            }
        }
        Label {
            objectName: "welcomeHello"
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Hi, I'm Hex")
            font.pixelSize: 34
            font.weight: Font.DemiBold
            color: Theme.text
            opacity: intro.keys([[10.1, 0], [10.6, 1]])
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("I run entirely on your computer. Let's make me yours.")
            font.pixelSize: 15
            color: Theme.textMuted
            opacity: intro.keys([[10.35, 0], [10.85, 1]])
        }
        Item {
            width: 1
            height: 4
        }
        HxButton {
            objectName: "welcomeStart"
            anchors.horizontalCenter: parent.horizontalCenter
            kind: "accent"
            cornerRadius: height / 2
            leftPadding: 22
            rightPadding: 22
            padding: 10
            font.weight: Font.DemiBold
            text: qsTr("Get started")
            opacity: intro.keys([[10.6, 0], [11.1, 1]])
            enabled: intro.time >= 10.6
            onClicked: intro.startRequested()
        }
    }

    HxButton {
        objectName: "welcomeSkip"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 18
        kind: "plain"
        fill: "transparent"
        cornerRadius: height / 2
        edge: Theme.hairline
        text: qsTr("Skip")
        visible: !intro.done
        onClicked: intro.skip()
    }
}
