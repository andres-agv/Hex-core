import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Interfaz: tema, color de acento e idioma, cómo arranca y se
// cierra Hex y si avisa. Todo se aplica al momento.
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
                    model: Theme.themeChoices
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
                    model: Theme.accentChoices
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

    SettingsGroup {
        title: qsTr("Startup and closing")
        SettingRow {
            title: qsTr("Open Hex when the computer starts")
            // Solo un Hex instalado se apunta: una copia suelta no.
            description: SystemStart.available
                ? qsTr("It starts in the background, with its icon next to the clock.")
                : qsTr("Only for an installed Hex.")
            HxSwitch {
                objectName: "settingsStartWithSystem"
                text: qsTr("Open Hex when the computer starts")
                enabled: SystemStart.available
                on: SystemStart.available && page.settings.startWithSystem
                onClicked: page.settings.startWithSystem = !page.settings.startWithSystem
            }
        }
        SettingRow {
            title: qsTr("Keep running when the window is closed")
            description: qsTr("The phone and the lent engine keep working. To quit, use the icon next to the clock.")
            HxSwitch {
                objectName: "settingsKeepInBackground"
                text: qsTr("Keep running when the window is closed")
                on: page.settings.keepInBackground
                onClicked: page.settings.keepInBackground = !page.settings.keepInBackground
            }
        }
    }

    SettingsGroup {
        title: qsTr("Notifications")
        SettingRow {
            title: qsTr("Notify me")
            description: qsTr("When a long answer ends, the agent needs your permission, the Studio finishes or a watcher sees something. Nothing appears for what you already have in front of you.")
            HxSwitch {
                objectName: "settingsNotifications"
                text: qsTr("Notify me")
                on: page.settings.notifications
                onClicked: page.settings.notifications = !page.settings.notifications
            }
        }
    }
}
