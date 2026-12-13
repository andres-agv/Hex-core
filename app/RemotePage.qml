import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import HexCore.Backend

// Configuración › Acceso externo: usar Hex desde el móvil. Cada forma de
// llegar (la red local y Tailscale) tiene su interruptor; al encenderla sale
// su QR con la dirección. Arriba, la cuenta con la que se entra (la del móvil
// y la de los equipos que usan el motor); debajo, los aparatos conectados.
SettingsPage {
    id: page
    objectName: "remotePage"
    required property AppSettings settings
    // null si la aplicación no lo creó (pruebas).
    property RemoteServer remote: null
    property EngineServer lender: null

    readonly property bool lanOn: settings.lanAccess && remote !== null
    readonly property bool tailscaleOn: settings.tailscaleAccess && remote !== null
    readonly property bool qrValid: page.remote !== null && page.remote.qrPath !== ""
    readonly property bool tailscaleQrValid: page.remote !== null && page.remote.tailscaleQrPath !== ""
    readonly property RemoteAccount account: remote ? remote.account : null
    property bool changingAccount: false
    property bool confirmDelete: false

    SettingsNote {
        Layout.fillWidth: true
        leftPadding: 2
        text: qsTr("From your phone: your conversations, writing, the answer as it comes and photos from the camera. The model keeps running on this computer, so Hex has to be open here.")
    }

    SettingsGroup {
        title: qsTr("Account")
        visible: page.account !== null
        SettingRow {
            title: page.account && page.account.exists ? page.account.user : qsTr("No account yet")
            descriptionName: "remoteAccountState"
            description: page.account && page.account.exists
                ? qsTr("Your phone and your other computers sign in with it, at home and through Tailscale.")
                : qsTr("Create it here, or from the first phone or computer that connects from home. Until then nobody can sign in.")
            SettingsButton {
                objectName: "remoteAccountChange"
                visible: page.account !== null && page.account.exists
                text: page.changingAccount ? qsTr("Cancel") : qsTr("Change")
                onClicked: {
                    page.changingAccount = !page.changingAccount
                    page.confirmDelete = false
                }
            }
            SettingsButton {
                objectName: "remoteAccountDelete"
                visible: page.account !== null && page.account.exists
                kind: page.confirmDelete ? "accent" : "quiet"
                text: page.confirmDelete ? qsTr("Yes, delete it") : qsTr("Delete")
                onClicked: {
                    if (!page.confirmDelete) {
                        page.confirmDelete = true
                        return
                    }
                    page.confirmDelete = false
                    page.changingAccount = false
                    page.account.reset()
                }
            }
            below: AccountForm {
                id: accountForm
                objectName: "remoteAccountForm"
                visible: page.account !== null && (!page.account.exists || page.changingAccount)
                Layout.topMargin: 6
                creating: true
                buttonText: page.account && page.account.exists ? qsTr("Change the account") : qsTr("Create the account")
                presetUser: page.account ? page.account.user : ""
                onSubmitted: (user, password) => {
                    const ok = page.account.exists ? page.account.change(user, password) : page.account.create(user, password)
                    if (ok) {
                        page.changingAccount = false
                        clear()
                    }
                }
            }
        }
        SettingRow {
            visible: page.confirmDelete || page.changingAccount
            descriptionName: "remoteAccountWarning"
            description: page.confirmDelete
                ? qsTr("Deleting it signs everyone out, and the first one to arrive from home will create a new one.")
                : qsTr("Changing it signs out every phone and computer: they will have to sign in again.")
        }
    }

    SettingsGroup {
        title: qsTr("Local network")
        SettingRow {
            title: qsTr("Local network")
            descriptionName: "remoteLanState"
            description: !page.remote ? qsTr("Not available in this window.")
                       : !page.settings.lanAccess ? qsTr("At home, on the same Wi-Fi, without installing anything. Hex listens to nothing while it is off.")
                       : page.remote.listening ? qsTr("Listening at %1").arg(page.remote.baseUrl || qsTr("(no local network address)"))
                       : qsTr("It could not listen: %1").arg(page.remote.error)
            descriptionColor: page.lanOn && !page.remote.listening ? Theme.danger : Theme.textMuted
            SegmentBar {
                objectName: "remoteLanPill"
                enabled: page.remote !== null
                Segment {
                    objectName: "remoteLanOn"
                    text: qsTr("On")
                    checked: page.settings.lanAccess
                    onClicked: page.settings.lanAccess = true
                }
                Segment {
                    objectName: "remoteLanOff"
                    text: qsTr("Turned off")
                    checked: !page.settings.lanAccess
                    onClicked: page.settings.lanAccess = false
                }
            }
        }
        SettingRow {
            visible: page.lanOn && page.remote.listening && page.remote.addresses.length > 1
            title: qsTr("Network")
            description: qsTr("This computer is on more than one network. Choose the one your phone is on.")
            SettingsCombo {
                objectName: "remoteAddress"
                model: page.remote ? page.remote.addresses : []
                chosenIndex: page.remote ? Math.max(0, page.remote.addresses.indexOf(page.remote.address)) : 0
                onActivated: index => page.remote.setAddress(page.remote.addresses[index])
            }
        }
        SettingRow {
            visible: page.lanOn && page.remote.listening && page.remote.address === ""
            descriptionName: "remoteNoNetwork"
            description: qsTr("This computer does not seem to be connected to a local network.")
            descriptionColor: Theme.danger
            SettingsButton {
                text: qsTr("Look again")
                onClicked: page.remote.refreshAddresses()
            }
        }
        SettingRow {
            visible: page.lanOn && page.remote.listening && page.remote.address !== ""
            title: qsTr("Connect a phone")
            below: RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 12
                spacing: 24
                // El QR, sobre blanco y con su margen, para que cualquier cámara lo lea.
                Rectangle {
                    objectName: "remoteQr"
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 196
                    implicitHeight: 196
                    radius: 10
                    color: "white"
                    opacity: page.qrValid ? 1 : 0.15
                    Shape {
                        visible: page.remote !== null && page.remote.qrSize > 0
                        readonly property real module: (parent.width - 24) / Math.max(1, page.remote ? page.remote.qrSize : 1)
                        x: 12
                        y: 12
                        width: page.remote ? page.remote.qrSize : 0
                        height: width
                        scale: module
                        transformOrigin: Item.TopLeft
                        ShapePath {
                            strokeColor: "transparent"
                            fillColor: "black"
                            PathSvg { path: page.remote ? page.remote.qrPath : "" }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Theme.textSoft
                        font.pixelSize: Theme.fontSettings
                        lineHeight: 1.25
                        text: qsTr("1. Connect the phone to the same Wi-Fi as this computer.\n2. Scan the code with the phone's camera, or type the address below in its browser.\n3. Hex opens, with nothing to pair. From the browser's menu you can add it to the home screen.")
                    }
                    PairingLink {
                        objectName: "remotePairingLink"
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        url: page.remote ? page.remote.baseUrl : ""
                        valid: page.qrValid
                    }
                }
            }
        }
        SettingRow {
            visible: page.lanOn
            descriptionName: "remoteUnencrypted"
            description: qsTr("On the local network the connection is not encrypted: someone on the same network could read what is sent. Use it at home, not on a shared or public Wi-Fi. The first time, Windows may ask whether Hex can use the network: allow it on private networks.")
        }
    }

    SettingsGroup {
        title: qsTr("Tailscale")
        SettingRow {
            title: qsTr("Tailscale")
            descriptionName: "remoteTailscaleState"
            description: !page.remote ? qsTr("Not available in this window.")
                       : !page.settings.tailscaleAccess ? qsTr("From anywhere, encrypted, with the Tailscale app on this computer and on the phone, both signed in to the same account.")
                       : !page.remote.listening ? qsTr("It could not listen: %1").arg(page.remote.error)
                       : page.remote.tailscaleAddress === "" ? qsTr("Tailscale is not connected on this computer.")
                       : qsTr("Listening at %1").arg(page.remote.tailscaleUrl)
            descriptionColor: page.tailscaleOn && (!page.remote.listening || page.remote.tailscaleAddress === "") ? Theme.danger : Theme.textMuted
            SegmentBar {
                objectName: "remoteTailscalePill"
                enabled: page.remote !== null
                Segment {
                    objectName: "remoteTailscaleOn"
                    text: qsTr("On")
                    checked: page.settings.tailscaleAccess
                    onClicked: page.settings.tailscaleAccess = true
                }
                Segment {
                    objectName: "remoteTailscaleOff"
                    text: qsTr("Turned off")
                    checked: !page.settings.tailscaleAccess
                    onClicked: page.settings.tailscaleAccess = false
                }
            }
        }
        // Encendido pero este equipo no tiene dirección de Tailscale: no está
        // instalado, o está sin conectar.
        SettingRow {
            visible: page.tailscaleOn && page.remote.listening && page.remote.tailscaleAddress === ""
            descriptionName: "remoteNoTailscale"
            description: qsTr("Install Tailscale on this computer, or open it and connect, and look again.")
            RowLayout {
                spacing: 8
                SettingsButton {
                    objectName: "remoteGetTailscale"
                    kind: "quiet"
                    text: qsTr("Get Tailscale")
                    onClicked: Qt.openUrlExternally("https://tailscale.com/download")
                }
                SettingsButton {
                    objectName: "remoteTailscaleLookAgain"
                    text: qsTr("Look again")
                    onClicked: page.remote.refreshAddresses()
                }
            }
        }
        SettingRow {
            visible: page.tailscaleOn && page.remote.listening && page.remote.tailscaleAddress !== ""
            title: qsTr("Connect a phone")
            below: RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 12
                spacing: 24
                Rectangle {
                    objectName: "remoteTailscaleQr"
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 196
                    implicitHeight: 196
                    radius: 10
                    color: "white"
                    opacity: page.tailscaleQrValid ? 1 : 0.15
                    Shape {
                        visible: page.remote !== null && page.remote.tailscaleQrSize > 0
                        readonly property real module: (parent.width - 24) / Math.max(1, page.remote ? page.remote.tailscaleQrSize : 1)
                        x: 12
                        y: 12
                        width: page.remote ? page.remote.tailscaleQrSize : 0
                        height: width
                        scale: module
                        transformOrigin: Item.TopLeft
                        ShapePath {
                            strokeColor: "transparent"
                            fillColor: "black"
                            PathSvg { path: page.remote ? page.remote.tailscaleQrPath : "" }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Theme.textSoft
                        font.pixelSize: Theme.fontSettings
                        lineHeight: 1.25
                        text: qsTr("1. Install Tailscale on the phone and sign in with the same account as on this computer.\n2. With Tailscale connected on the phone, scan the code with its camera, or type the address below in its browser.\n3. Hex opens, with nothing to pair. From the browser's menu you can add it to the home screen.")
                    }
                    PairingLink {
                        objectName: "remoteTailscalePairingLink"
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        url: page.remote ? page.remote.tailscaleUrl : ""
                        valid: page.tailscaleQrValid
                    }
                }
            }
        }
        SettingRow {
            visible: page.tailscaleOn
            descriptionName: "remoteTailscaleNote"
            description: qsTr("Tailscale encrypts the connection, so it also works away from home. Only the devices of your Tailscale account can reach this computer.")
        }
    }

    SettingsGroup {
        title: qsTr("Connected devices")
        SettingRow {
            visible: !page.remote || page.remote.devices.length === 0
            descriptionName: "remoteNoDevices"
            description: qsTr("None yet.")
        }
        Repeater {
            objectName: "remoteDevices"
            model: page.remote ? page.remote.devices : []
            SettingRow {
                required property var modelData
                objectName: "remoteDevice_" + modelData.id
                title: modelData.name
                description: modelData.online
                    ? qsTr("First seen on %1 · connected now").arg(modelData.paired.toLocaleDateString(Qt.locale(), Locale.ShortFormat))
                    : qsTr("First seen on %1 · last seen %2")
                          .arg(modelData.paired.toLocaleDateString(Qt.locale(), Locale.ShortFormat))
                          .arg(modelData.lastSeen.toLocaleString(Qt.locale(), Locale.ShortFormat))
                SettingsButton {
                    objectName: "remoteRemoveDevice"
                    kind: "quiet"
                    text: qsTr("Remove")
                    onClicked: page.remote.removeDevice(modelData.id)
                }
            }
        }
        SettingRow {
            visible: page.remote !== null && page.remote.devices.length > 0
            description: qsTr("Removing one disconnects it; it comes back if it opens Hex again from the home network or Tailscale. To keep everyone out, turn the access off.")
        }
    }

    LendEngineGroup {
        Layout.fillWidth: true
        settings: page.settings
        lender: page.lender
    }
}
