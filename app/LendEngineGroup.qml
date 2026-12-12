import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Acceso externo › Prestar el motor: que otro equipo de casa use el modelo de
// la tarjeta de este (`EngineServer`). El primero que se empareja desde casa se
// queda con él; para otro, se abre el emparejamiento un rato. Debajo, los
// equipos emparejados, para quitarlos.
ColumnLayout {
    id: group
    objectName: "lendEngineGroup"
    required property AppSettings settings
    // null si la aplicación no lo creó (pruebas).
    property EngineServer lender: null
    readonly property bool on: settings.lendEngine && lender !== null
    spacing: 14

    SettingsGroup {
        Layout.fillWidth: true
        title: qsTr("Lend the engine to another computer")
        SettingRow {
            title: qsTr("Lend the engine")
            descriptionName: "lendState"
            description: !group.lender ? qsTr("Not available in this window.")
                : !group.settings.lendEngine ? qsTr("Another Hex at home (a laptop, another PC) uses the model on this graphics card; its tools, conversations and memory stay on that computer.")
                : !group.lender.listening ? qsTr("It could not listen: %1").arg(group.lender.error)
                : group.lender.lentTo !== "" ? qsTr("%1 is using the engine now.").arg(group.lender.lentTo)
                : group.lender.devices.length === 0 ? qsTr("Waiting: the first computer at home that pairs keeps it. In it, Settings › Engine and model › Another computer.")
                : qsTr("Ready. While another computer uses it, this one releases its own model.")
            descriptionColor: group.on && !group.lender.listening ? Theme.danger : Theme.textMuted
            SegmentBar {
                objectName: "lendPill"
                enabled: group.lender !== null
                Segment {
                    objectName: "lendOn"
                    text: qsTr("On")
                    checked: group.settings.lendEngine
                    onClicked: group.settings.lendEngine = true
                }
                Segment {
                    objectName: "lendOff"
                    text: qsTr("Off")
                    checked: !group.settings.lendEngine
                    onClicked: group.settings.lendEngine = false
                }
            }
        }
        SettingRow {
            visible: group.on && group.lender.devices.length > 0
            title: qsTr("Pair another computer")
            descriptionName: "lendPairingState"
            description: group.lender && group.lender.pairingOpen
                ? qsTr("Open for ten minutes: pair it now from the other computer.")
                : qsTr("Only the computers already paired can use it. To add another, open pairing for a while.")
            SettingsButton {
                objectName: "lendOpenPairing"
                text: group.lender && group.lender.pairingOpen ? qsTr("Close") : qsTr("Allow for 10 minutes")
                onClicked: group.lender.pairingOpen ? group.lender.closePairing() : group.lender.openPairing()
            }
        }
        SettingRow {
            visible: group.on
            description: qsTr("Through the home network it goes unencrypted; through Tailscale, encrypted, and only for computers already paired at home.")
        }
    }

    SettingsGroup {
        Layout.fillWidth: true
        visible: group.lender !== null && group.lender.devices.length > 0
        title: qsTr("Computers that use this engine")
        Repeater {
            objectName: "lendDevices"
            model: group.lender ? group.lender.devices : []
            SettingRow {
                required property var modelData
                title: modelData.name
                description: qsTr("Paired on %1 · last seen %2")
                    .arg(modelData.paired.toLocaleDateString(Qt.locale(), Locale.ShortFormat))
                    .arg(modelData.lastSeen.toLocaleString(Qt.locale(), Locale.ShortFormat))
                SettingsButton {
                    objectName: "lendRemoveDevice"
                    kind: "quiet"
                    text: qsTr("Remove")
                    onClicked: group.lender.removeDevice(modelData.id)
                }
            }
        }
    }
}
