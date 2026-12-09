import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Interfaz: tema, color de acento e idioma. Todo se aplica al
// momento.
SettingsPage {
    id: page
    required property AppSettings settings

    SettingsGroup {
        title: qsTr("Appearance")
        SettingRow {
            title: qsTr("Theme")
            description: qsTr("The colours of the whole window.")
            // Cada tema, en pequeño: su ventana con la barra, una burbuja y
            // el acento, y su nombre debajo.
            below: Flow {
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
                        objectName: "settingsTheme_" + modelData.id
                        themeId: modelData.id
                        accent: page.settings.accent
                        chosen: page.settings.theme === modelData.id
                        text: modelData.name
                        onClicked: page.settings.theme = modelData.id
                    }
                }
            }
        }
        SettingRow {
            title: qsTr("Accent colour")
            description: qsTr("For the selection, the main buttons and the links.")
            // Cada acento, un círculo de su color (el tono del tema puesto)
            // con su nombre debajo.
            below: Flow {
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
                        objectName: "settingsAccent_" + modelData.id
                        accentId: modelData.id
                        chosen: page.settings.accent === modelData.id
                        text: modelData.name
                        onClicked: page.settings.accent = modelData.id
                    }
                }
            }
        }
        SettingRow {
            title: qsTr("Language")
            description: qsTr("It changes at once, without reloading anything.")
            SettingsCombo {
                id: languageBox
                objectName: "settingsLanguage"
                // Los nombres de los idiomas van en su idioma, sin traducir.
                readonly property var codes: ["", "en", "es"]
                Layout.preferredWidth: 200
                model: [qsTr("System"), "English", "Español"]
                chosenIndex: Math.max(0, codes.indexOf(page.settings.language))
                onActivated: index => {
                    page.settings.language = codes[index]
                    // Al elegir, el ComboBox suelta el enlace: se vuelve a atar.
                    follow()
                }
            }
        }
    }
}
