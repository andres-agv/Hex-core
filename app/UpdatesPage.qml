import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Actualizaciones: la versión de Hex y la del motor, con lo
// publicado y su descarga.
SettingsPage {
    id: page
    required property ChatSession chat
    required property AppSettings settings
    required property EngineManager engineManager
    required property AppUpdater updater
    readonly property bool spanish: Helpers.spanish(settings.language)
    // Volver a ver la bienvenida del primer arranque.
    signal welcomeRequested()

    SettingsGroup {
        title: "Hex"
        SettingRow {
            id: appCard
            objectName: "appCard"
            readonly property var release: page.updater.available
            readonly property bool hasRelease: release.version !== undefined
            readonly property bool busy: page.updater.state === "downloading" || page.updater.state === "verifying"
            title: qsTr("This version: %1").arg(page.updater.currentVersion)
            descriptionName: "appInstalledNote"
            description: page.updater.installed
                ? qsTr("Updates install by themselves: Hex closes, updates and opens again. Your conversations and settings are kept.")
                : Qt.platform.os === "linux"
                ? qsTr("This copy is not the Hex AppImage: the update opens the new AppImage from the updates folder. This copy is not touched.")
                : qsTr("This copy was not installed with the installer: the update opens the installer, which puts Hex in its place. This copy is not touched.")

            SettingsButton {
                objectName: "appAction"
                visible: page.updater.updateAvailable
                kind: appCard.busy ? "plain" : "accent"
                text: appCard.busy ? qsTr("Pause")
                    : page.updater.state === "ready" ? (page.updater.installed ? qsTr("Restart and update")
                                                        : Qt.platform.os === "linux" ? qsTr("Open the new version") : qsTr("Open the installer"))
                    : page.updater.state === "paused" ? qsTr("Resume")
                    : page.updater.state === "failed" ? qsTr("Try again")
                    : qsTr("Download update")
                enabled: page.updater.folder !== "" && (page.updater.state !== "ready" || page.chat.state !== ChatSession.Generating)
                onClicked: appCard.busy ? page.updater.pause()
                    : page.updater.state === "ready" ? page.updater.installNow()
                    : page.updater.download()
            }
            SettingsButton {
                objectName: "appCheck"
                visible: !appCard.busy
                text: qsTr("Check for updates")
                enabled: page.updater.manifestState !== "loading"
                onClicked: page.updater.check()
            }

            below: [
                SettingsNote {
                    objectName: "appAvailable"
                    Layout.fillWidth: true
                    visible: text !== ""
                    color: page.updater.manifestState === "error" ? Theme.danger : Theme.textDim
                    text: page.updater.manifestState === "loading" ? qsTr("Looking for a new version…")
                        : page.updater.manifestState === "error" ? page.updater.manifestError
                        : !appCard.hasRelease ? ""
                        : page.updater.updateAvailable
                          ? qsTr("Version %1 is available (%2).").arg(appCard.release.version).arg(Helpers.megabytes(appCard.release.size))
                            + ((page.spanish ? appCard.release.notesEs : appCard.release.notesEn) !== ""
                               ? " " + (page.spanish ? appCard.release.notesEs : appCard.release.notesEn) : "")
                        : qsTr("It is the latest version.")
                },
                DownloadProgress {
                    visible: appCard.busy || page.updater.state === "paused"
                    fraction: page.updater.received / Math.max(1, page.updater.total)
                },
                SettingsNote {
                    objectName: "appProgress"
                    Layout.fillWidth: true
                    visible: text !== ""
                    color: page.updater.error !== "" && !appCard.busy ? Theme.danger : Theme.textDim
                    text: page.updater.state === "verifying"
                          ? qsTr("Checking what was already downloaded… %1 of %2").arg(Helpers.megabytes(page.updater.received)).arg(Helpers.megabytes(page.updater.total))
                        : page.updater.state === "downloading"
                          ? qsTr("Downloading… %1 of %2").arg(Helpers.megabytes(page.updater.received)).arg(Helpers.megabytes(page.updater.total))
                        : page.updater.error !== "" ? page.updater.error
                        : page.updater.state === "paused"
                          ? qsTr("Paused at %1 of %2.").arg(Helpers.megabytes(page.updater.received)).arg(Helpers.megabytes(page.updater.total))
                        : page.updater.state === "ready" ? qsTr("Downloaded and checked. The conversation is saved before closing.")
                        : ""
                }
            ]
        }
        SettingRow {
            title: qsTr("Welcome")
            description: qsTr("See the introduction to Hex and Héctor again. Nothing changes unless you change it.")
            SettingsButton {
                objectName: "welcomeAgain"
                text: qsTr("Watch")
                onClicked: page.welcomeRequested()
            }
        }
    }
    EngineGroup {
        objectName: "engineUpdates"
        chat: page.chat
        settings: page.settings
        engineManager: page.engineManager
    }
}
