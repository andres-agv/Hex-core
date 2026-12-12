import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Conversación: cómo responde el modelo (la temperatura) y, en
// el modo agente, lo que se cambie del perfil del modelo cargado.
SettingsPage {
    id: page
    required property AppSettings settings
    required property ChatSession chat
    // Mientras se pone lo guardado en el campo, escribirlo no lo vuelve a guardar.
    property bool loading: false

    // Vuelve a poner en pantalla lo guardado (al abrir los ajustes).
    function load() {
        loading = true
        temperatureField.text = settings.temperature < 0 ? "0.7" : String(settings.temperature)
        loading = false
    }
    Component.onCompleted: load()

    // La temperatura escrita, o -1 si no es un número de 0 a 2.
    function typedTemperature() {
        const text = temperatureField.text.trim().replace(",", ".")
        const value = Number(text)
        return text !== "" && isFinite(value) && value >= 0 && value <= 2 ? value : -1
    }

    SettingsGroup {
        title: qsTr("Answers")
        SettingRow {
            title: qsTr("Temperature")
            description: qsTr("Lower is more predictable, higher more varied. It applies from the next message.")
            SettingsField {
                id: temperatureField
                objectName: "settingsTemperature"
                visible: page.settings.temperature >= 0
                placeholderText: qsTr("0 to 2")
                Layout.preferredWidth: 72
                horizontalAlignment: TextInput.AlignHCenter
                // Se aplica según se escribe, si lo escrito vale.
                onTextChanged: if (!page.loading && page.settings.temperature >= 0 && page.typedTemperature() >= 0)
                                   page.settings.temperature = page.typedTemperature()
            }
            SegmentBar {
                Segment {
                    objectName: "settingsTemperatureDefault"
                    text: qsTr("The engine's")
                    checked: page.settings.temperature < 0
                    onClicked: page.settings.temperature = -1
                }
                Segment {
                    objectName: "settingsTemperatureCustom"
                    text: qsTr("Custom")
                    hint: qsTr("0 to 2")
                    checked: page.settings.temperature >= 0
                    onClicked: page.settings.temperature = Math.max(0, page.typedTemperature())
                }
            }
        }
    }
    AgentProfileGroup {
        settings: page.settings
        chat: page.chat
    }
}
