import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Datos: dónde se guardan las conversaciones y los ajustes.
SettingsPage {
    id: page
    required property AppSettings settings

    SettingsGroup {
        title: qsTr("Storage")
        SettingRow {
            title: qsTr("Data folder")
            description: page.settings.dataFolder === ""
                         ? qsTr("Nothing is being saved to disk in this session.")
                         : qsTr("Conversations, their images and these settings are kept in:")
            below: CopyablePath {
                objectName: "settingsDataFolder"
                visible: page.settings.dataFolder !== ""
                Layout.fillWidth: true
                color: Theme.text
                text: page.settings.dataFolder
            }
        }
    }
}
