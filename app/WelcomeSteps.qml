import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// La mitad derecha de los pasos de la bienvenida: los puntos de avance, lo que
// se elige en cada paso (idioma, aspecto, modelo y nombre) y Atrás / Siguiente.
// Todo se guarda en los ajustes en el momento, así que cerrar a medias no pierde
// nada.
Item {
    id: pane
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engines
    property int step: 0
    property string modelKey: ""
    signal backRequested()
    signal nextRequested()
    signal modelChosen(string key)

    // El idioma en que se ve ahora: el elegido o, sin elegir, el del sistema.
    readonly property string language: settings.language !== "" ? settings.language
                                       : Qt.locale().name.startsWith("es") ? "es" : "en"

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 40
        anchors.bottomMargin: 26
        anchors.rightMargin: 52
        anchors.leftMargin: 90
        spacing: 0

        // Los puntos: el paso en curso, largo; los hechos, a medias.
        Row {
            Layout.alignment: Qt.AlignRight
            spacing: 6
            Repeater {
                model: 4
                Rectangle {
                    required property int index
                    width: index === pane.step ? 34 : 22
                    height: 4
                    radius: 2
                    color: index === pane.step ? Theme.accent
                         : index < pane.step ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.45)
                         : Theme.surface
                    Behavior on width { NumberAnimation { duration: 300 } }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                id: content
                objectName: "welcomeContent"
                width: parent.width
                anchors.verticalCenter: parent.verticalCenter
                spacing: 18
                // Cada paso entra desde la derecha.
                property real shift: 0
                transform: Translate { x: content.shift }
                Connections {
                    target: pane
                    function onStepChanged() { enter.restart() }
                }
                ParallelAnimation {
                    id: enter
                    NumberAnimation { target: content; property: "opacity"; from: 0; to: 1; duration: 550; easing.type: Easing.OutCubic }
                    NumberAnimation { target: content; property: "shift"; from: 30; to: 0; duration: 550; easing.type: Easing.OutCubic }
                }

                // ---- 1: el idioma ----
                ColumnLayout {
                    visible: pane.step === 0
                    Layout.fillWidth: true
                    spacing: 18
                    Label {
                        text: qsTr("Which language shall we speak?")
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Label {
                        Layout.topMargin: -10
                        text: qsTr("You can change it any time in Settings.")
                        font.pixelSize: 14
                        color: Theme.textMuted
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Repeater {
                            // Los nombres de los idiomas van en su idioma, sin traducir.
                            model: [{ code: "es", name: "Español", where: "España, Latinoamérica" },
                                    { code: "en", name: "English", where: "International" }]
                            AbstractButton {
                                id: languageCard
                                required property var modelData
                                readonly property bool picked: pane.language === modelData.code
                                objectName: "welcomeLanguage_" + modelData.code
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                hoverEnabled: true
                                Accessible.name: modelData.name
                                onClicked: pane.settings.language = modelData.code
                                implicitHeight: 80
                                background: Rectangle {
                                    radius: 14
                                    color: languageCard.hovered ? Theme.surface : Theme.card
                                    border.width: languageCard.picked ? 2 : 1
                                    border.color: languageCard.picked ? Theme.accent : Theme.hairline
                                }
                                contentItem: Column {
                                    leftPadding: 18
                                    topPadding: 18
                                    spacing: 4
                                    Label {
                                        text: languageCard.modelData.name
                                        font.pixelSize: 17
                                        font.weight: Font.DemiBold
                                        color: Theme.text
                                    }
                                    Label {
                                        text: languageCard.modelData.where
                                        font.pixelSize: 13
                                        color: Theme.textMuted
                                    }
                                }
                            }
                        }
                    }
                }

                // ---- 2: el aspecto ----
                ColumnLayout {
                    visible: pane.step === 1
                    Layout.fillWidth: true
                    spacing: 18
                    Label {
                        text: qsTr("How do you want it to look?")
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Label {
                        Layout.topMargin: -10
                        text: qsTr("Theme and accent colour. Applied right away.")
                        font.pixelSize: 14
                        color: Theme.textMuted
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 14
                        Repeater {
                            model: [
                                { id: "graphite", name: qsTr("Graphite") },
                                { id: "black", name: qsTr("Black") },
                                { id: "light", name: qsTr("Light", "theme") }
                            ]
                            ThemeCard {
                                required property var modelData
                                objectName: "welcomeTheme_" + modelData.id
                                themeId: modelData.id
                                accent: pane.settings.accent
                                chosen: pane.settings.theme === modelData.id
                                text: modelData.name
                                onClicked: pane.settings.theme = modelData.id
                            }
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [
                                { id: "mint", name: qsTr("Mint") },
                                { id: "blue", name: qsTr("Blue") },
                                { id: "violet", name: qsTr("Violet") },
                                { id: "amber", name: qsTr("Amber") },
                                { id: "rose", name: qsTr("Rose") },
                                { id: "neutral", name: qsTr("Neutral", "accent") }
                            ]
                            AccentChip {
                                required property var modelData
                                objectName: "welcomeAccent_" + modelData.id
                                accentId: modelData.id
                                chosen: pane.settings.accent === modelData.id
                                text: modelData.name
                                onClicked: pane.settings.accent = modelData.id
                            }
                        }
                    }
                }

                // ---- 3: el modelo ----
                WelcomeModels {
                    visible: pane.step === 2
                    Layout.fillWidth: true
                    settings: pane.settings
                    models: pane.models
                    chosenKey: pane.modelKey
                    onChosen: key => pane.modelChosen(key)
                }

                // ---- 4: el nombre y lo que falta por bajar ----
                ColumnLayout {
                    visible: pane.step === 3
                    Layout.fillWidth: true
                    spacing: 18
                    Label {
                        text: qsTr("Almost there")
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Label {
                        Layout.topMargin: -10
                        text: qsTr("What should I call you? (optional)")
                        font.pixelSize: 14
                        color: Theme.textMuted
                    }
                    HxField {
                        objectName: "welcomeName"
                        Layout.fillWidth: true
                        fill: Theme.card
                        edge: Theme.hairline
                        padding: 12
                        leftPadding: 14
                        font.pixelSize: 15
                        placeholderText: qsTr("Your name")
                        text: pane.settings.userName
                        onTextEdited: pane.settings.userName = text.trim()
                    }
                    WelcomeDownloads {
                        id: wideDownloads
                        Layout.fillWidth: true
                        wide: true
                        settings: pane.settings
                        models: pane.models
                        engines: pane.engines
                        modelKey: pane.modelKey
                    }
                    Label {
                        objectName: "welcomeReadyNote"
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: wideDownloads.allReady ? qsTr("Everything downloaded and checked.")
                              : pane.settings.modelPath === "" && pane.modelKey === ""
                                ? qsTr("You haven't chosen a model: you can do it later in Settings › Models.")
                                : qsTr("You can go in now: the model loads as soon as it finishes downloading.")
                        font.pixelSize: 13
                        color: Theme.textMuted
                    }
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 10
            HxButton {
                objectName: "welcomeBack"
                visible: pane.step > 0
                kind: "plain"
                fill: "transparent"
                edge: Theme.hairline
                cornerRadius: height / 2
                padding: 9
                leftPadding: 18
                rightPadding: 18
                text: qsTr("Back")
                onClicked: pane.backRequested()
            }
            HxButton {
                objectName: "welcomeNext"
                kind: "accent"
                cornerRadius: height / 2
                padding: 10
                leftPadding: 22
                rightPadding: 22
                font.weight: Font.DemiBold
                text: pane.step === 3 ? qsTr("Enter Hex")
                    : pane.step === 2 && pane.modelKey === "" && pane.settings.modelPath === "" ? qsTr("Choose later")
                    : qsTr("Next")
                onClicked: pane.nextRequested()
            }
        }
    }
}
