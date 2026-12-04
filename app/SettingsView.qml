import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// Los ajustes, a ventana completa: el menú de secciones va en la barra lateral
// (Main.qml) y aquí se enseña la sección elegida.
//
// Motor, modelo y contexto se editan en borrador y se aplican juntos con su
// botón, porque recargan el modelo. Lo demás se aplica según se cambia.
Item {
    id: view

    required property ChatSession chat
    required property AppSettings settings
    // Qué sección se enseña: el índice dentro de `sections` de Main.qml.
    property int section: 0

    property bool draftAuto: true
    property bool loading: false

    function load() {
        loading = true
        runtimeField.text = settings.runtimePath
        modelField.text = settings.modelPath
        draftAuto = settings.contextTokens === 0
        contextBox.value = settings.contextTokens > 0 ? settings.contextTokens : 8192
        temperatureField.text = settings.temperature < 0 ? "0.7" : String(settings.temperature)
        loading = false
    }

    // La temperatura escrita, o -1 si no es un número de 0 a 2.
    function typedTemperature() {
        const text = temperatureField.text.trim().replace(",", ".")
        const value = Number(text)
        return text !== "" && isFinite(value) && value >= 0 && value <= 2 ? value : -1
    }

    onVisibleChanged: if (visible) load()
    Component.onCompleted: load()

    FileDialog {
        id: runtimeDialog
        title: qsTr("Choose the engine")
        onAccepted: runtimeField.text = view.settings.localPath(selectedFile)
    }
    FileDialog {
        id: modelDialog
        title: qsTr("Choose the model")
        nameFilters: [qsTr("HNF models") + " (*.hnf)", qsTr("All files") + " (*)"]
        onAccepted: modelField.text = view.settings.localPath(selectedFile)
    }

    component Heading: Label {
        font.pixelSize: 18
        font.weight: Font.Medium
        color: Theme.text
        bottomPadding: 8
    }
    component Caption: Label {
        font.pixelSize: Theme.fontSize
        color: Theme.textMuted
        Layout.preferredWidth: 110
    }
    component Note: Label {
        font.pixelSize: Theme.fontSmall
        color: Theme.textDim
        wrapMode: Text.Wrap
    }

    StackLayout {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 28
        width: Math.min(parent.width - 48, Theme.readingWidth)
        currentIndex: view.section

        // ---- Motor y modelo ----
        ColumnLayout {
            spacing: 12
            Heading { text: qsTr("Engine and model") }

            RowLayout {
                spacing: 8
                Caption { text: qsTr("Engine") }
                HxField {
                    id: runtimeField
                    objectName: "settingsRuntime"
                    placeholderText: qsTr("Path to helios_runtime")
                    Layout.fillWidth: true
                }
                HxButton { text: qsTr("Browse…"); onClicked: runtimeDialog.open() }
            }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Model") }
                HxField {
                    id: modelField
                    objectName: "settingsModel"
                    placeholderText: qsTr("Path to the HNF model")
                    Layout.fillWidth: true
                }
                HxButton { text: qsTr("Browse…"); onClicked: modelDialog.open() }
            }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Context") }
                HxButton {
                    objectName: "settingsContextAuto"
                    text: qsTr("Automatic")
                    checked: view.draftAuto
                    onClicked: view.draftAuto = true
                }
                HxButton {
                    objectName: "settingsContextFixed"
                    text: qsTr("Fixed")
                    checked: !view.draftAuto
                    onClicked: view.draftAuto = false
                }
                SpinBox {
                    id: contextBox
                    objectName: "settingsContext"
                    visible: !view.draftAuto
                    editable: true
                    from: 1024
                    to: 1048576
                    stepSize: 1024
                }
                Note {
                    Layout.fillWidth: true
                    text: !view.draftAuto ? qsTr("tokens")
                        : view.settings.contextTokens === 0 && view.chat.contextLength > 0
                          ? qsTr("%1 tokens with this model").arg(view.chat.contextLength)
                          : qsTr("The engine chooses it from the free memory.")
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.topMargin: 8; height: 1; color: Theme.hairline }

            Note {
                Layout.fillWidth: true
                font.pixelSize: Theme.fontSize
                color: Theme.textMuted
                text: view.chat.architecture === "" ? qsTr("Nothing loaded.")
                    : qsTr("Loaded now: %1").arg(view.chat.architecture)
                      + " · " + (view.chat.vision ? qsTr("vision") : qsTr("text only"))
            }
            RowLayout {
                spacing: 12
                HxButton {
                    objectName: "settingsSave"
                    kind: "accent"
                    text: qsTr("Save and reload")
                    // A media respuesta no se cambia de modelo.
                    enabled: view.chat.state !== ChatSession.Generating
                    onClicked: view.settings.setEngine(runtimeField.text, modelField.text,
                                                       view.draftAuto ? 0 : contextBox.value)
                }
                Note {
                    Layout.fillWidth: true
                    text: qsTr("The conversation on screen is kept.")
                }
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Conversación ----
        ColumnLayout {
            spacing: 12
            Heading { text: qsTr("Conversation") }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Temperature") }
                HxButton {
                    objectName: "settingsTemperatureDefault"
                    text: qsTr("The engine's")
                    checked: view.settings.temperature < 0
                    onClicked: view.settings.temperature = -1
                }
                HxButton {
                    objectName: "settingsTemperatureCustom"
                    text: qsTr("Custom")
                    checked: view.settings.temperature >= 0
                    onClicked: view.settings.temperature = Math.max(0, view.typedTemperature())
                }
                HxField {
                    id: temperatureField
                    objectName: "settingsTemperature"
                    visible: view.settings.temperature >= 0
                    Layout.preferredWidth: 80
                    // Se aplica según se escribe, si lo escrito vale.
                    onTextChanged: if (!view.loading && view.settings.temperature >= 0 && view.typedTemperature() >= 0)
                                       view.settings.temperature = view.typedTemperature()
                }
                Note {
                    visible: view.settings.temperature >= 0
                    text: qsTr("0 to 2")
                }
                Item { Layout.fillWidth: true }
            }
            Note {
                Layout.fillWidth: true
                text: qsTr("Lower is more predictable, higher more varied. It applies from the next message.")
            }
            Heading {
                Layout.topMargin: 14
                text: qsTr("Web search")
            }
            Note {
                Layout.fillWidth: true
                text: qsTr("With the Web button on, Hex-core searches before answering: the model writes the query, the first pages are read and given to it as sources. Searches go to DuckDuckGo, or to Tavily if you put your own key here. The key is kept in the settings file on this computer.")
            }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Tavily key") }
                HxField {
                    objectName: "settingsTavilyKey"
                    Layout.preferredWidth: 340
                    echoMode: TextInput.Password
                    text: view.settings.tavilyKey
                    placeholderText: qsTr("None: DuckDuckGo")
                    onTextEdited: view.settings.tavilyKey = text
                }
                Item { Layout.fillWidth: true }
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Interfaz ----
        ColumnLayout {
            spacing: 12
            Heading { text: qsTr("Interface") }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Language") }
                HxButton {
                    objectName: "settingsLanguageSystem"
                    text: qsTr("System")
                    checked: view.settings.language === ""
                    onClicked: view.settings.language = ""
                }
                HxButton {
                    objectName: "settingsLanguageEn"
                    text: "English"
                    checked: view.settings.language === "en"
                    onClicked: view.settings.language = "en"
                }
                HxButton {
                    objectName: "settingsLanguageEs"
                    text: "Español"
                    checked: view.settings.language === "es"
                    onClicked: view.settings.language = "es"
                }
                Item { Layout.fillWidth: true }
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Datos ----
        ColumnLayout {
            spacing: 12
            Heading { text: qsTr("Data") }
            Note {
                Layout.fillWidth: true
                font.pixelSize: Theme.fontSize
                color: Theme.textMuted
                text: view.settings.dataFolder === ""
                      ? qsTr("Nothing is being saved to disk in this session.")
                      : qsTr("Conversations, their images and these settings are kept in:")
            }
            TextEdit {
                objectName: "settingsDataFolder"
                visible: view.settings.dataFolder !== ""
                Layout.fillWidth: true
                text: view.settings.dataFolder
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                color: Theme.text
                font.pixelSize: Theme.fontSize
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
            }
            Item { Layout.fillHeight: true }
        }
    }
}
