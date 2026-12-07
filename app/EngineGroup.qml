import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// El motor Héctor: la versión instalada, la publicada y su botón. Va en Motor y
// modelo (sin motor instalado) y en Actualizaciones.
SettingsGroup {
    id: group
    required property ChatSession chat
    required property AppSettings settings
    required property EngineManager engineManager
    readonly property bool engineBusy: engineManager.state === "downloading" || engineManager.state === "verifying"
    readonly property bool spanish: Helpers.spanish(settings.language)
    title: qsTr("Héctor engine")
    SettingRow {
        id: engineCard
        objectName: "engineCard"
        readonly property var release: group.engineManager.available
        readonly property bool hasRelease: release.version !== undefined
        readonly property bool inUse: group.engineManager.installedRuntime !== ""
                                      && Helpers.samePath(group.engineManager.installedRuntime, group.settings.runtimePath)
        title: qsTr("Installed version")
        descriptionName: "engineInstalled"
        description: group.engineManager.installedVersion === ""
                     ? qsTr("Not installed on this computer.")
                     : qsTr("Installed: version %1").arg(group.engineManager.installedVersion)
                       + (engineCard.inUse ? " · " + qsTr("in use") : "")

        SettingsButton {
            objectName: "engineAction"
            visible: engineCard.hasRelease && (group.engineManager.updateAvailable || group.engineManager.state === "paused"
                                               || group.engineManager.state === "failed" || group.engineBusy)
            kind: group.engineBusy ? "plain" : "accent"
            text: group.engineBusy ? qsTr("Pause")
                : group.engineManager.state === "paused" ? qsTr("Resume")
                : group.engineManager.state === "failed" ? qsTr("Try again")
                : group.engineManager.installedVersion === "" ? qsTr("Download and install")
                : qsTr("Update")
            enabled: group.engineManager.folder !== ""
            onClicked: group.engineBusy ? group.engineManager.pause() : group.engineManager.install()
        }
        SettingsButton {
            objectName: "engineUse"
            visible: group.engineManager.installedRuntime !== "" && !engineCard.inUse && !group.engineBusy
            text: qsTr("Use this engine")
            enabled: group.chat.state !== ChatSession.Generating
            onClicked: group.settings.setEngine(group.engineManager.installedRuntime, group.settings.modelPath,
                                               group.settings.contextTokens)
        }
        SettingsButton {
            objectName: "engineCheck"
            visible: !group.engineBusy
            text: qsTr("Check for updates")
            enabled: group.engineManager.manifestState !== "loading" && group.settings.engineManifest !== ""
            onClicked: group.engineManager.check()
        }

        below: [
            SettingsNote {
                objectName: "engineAvailable"
                Layout.fillWidth: true
                visible: text !== ""
                color: group.engineManager.manifestState === "error" ? Theme.danger : Theme.textDim
                text: group.settings.engineManifest === "" ? qsTr("There is no engine published for this computer.")
                    : group.engineManager.manifestState === "loading" ? qsTr("Looking for the published engine…")
                    : group.engineManager.manifestState === "error" ? group.engineManager.manifestError
                    : !engineCard.hasRelease ? ""
                    : group.engineManager.updateAvailable
                      ? qsTr("Version %1 is available (%2).").arg(engineCard.release.version).arg(Helpers.gigabytes(engineCard.release.size))
                        + ((group.spanish ? engineCard.release.notesEs : engineCard.release.notesEn) !== ""
                           ? " " + (group.spanish ? engineCard.release.notesEs : engineCard.release.notesEn) : "")
                    : qsTr("It is the latest version.")
            },
            DownloadProgress {
                visible: group.engineBusy || group.engineManager.state === "paused"
                fraction: group.engineManager.received / Math.max(1, group.engineManager.total)
            },
            SettingsNote {
                objectName: "engineProgress"
                Layout.fillWidth: true
                visible: text !== ""
                color: group.engineManager.error !== "" && !group.engineBusy ? Theme.danger : Theme.textDim
                text: group.engineManager.state === "verifying"
                      ? qsTr("Checking what was already downloaded… %1 of %2").arg(Helpers.gigabytes(group.engineManager.received)).arg(Helpers.gigabytes(group.engineManager.total))
                    : group.engineManager.state === "downloading"
                      ? qsTr("Downloading… %1 of %2").arg(Helpers.gigabytes(group.engineManager.received)).arg(Helpers.gigabytes(group.engineManager.total))
                    : group.engineManager.error !== "" ? group.engineManager.error
                    : group.engineManager.state === "paused"
                      ? qsTr("Paused at %1 of %2.").arg(Helpers.gigabytes(group.engineManager.received)).arg(Helpers.gigabytes(group.engineManager.total))
                    : ""
            }
        ]
    }
}
