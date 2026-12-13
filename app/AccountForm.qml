import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Usuario y contraseña de la cuenta de un Hex: para crearla (con la
// contraseña repetida) o para entrar. Comprueba lo que puede antes de pedir
// nada; lo demás lo dice quien la recibe (`error`).
ColumnLayout {
    id: form
    property bool creating: false
    property string buttonText: creating ? qsTr("Create the account") : qsTr("Sign in")
    property bool busy: false
    property string error: ""
    property string presetUser: ""
    property real fieldWidth: 280
    signal submitted(string user, string password)
    spacing: 8

    property string localError: ""

    function go() {
        if (busy)
            return
        if (user.text.trim() === "") {
            localError = qsTr("Choose a user name (up to 40 characters).")
            return
        }
        // El mínimo es para una contraseña nueva: para entrar vale la que haya.
        if (creating ? password.text.length < 10 : password.text === "") {
            localError = creating ? qsTr("The password needs at least 10 characters.") : qsTr("Write the password.")
            return
        }
        if (creating && password.text !== confirm.text) {
            localError = qsTr("The two passwords do not match.")
            return
        }
        localError = ""
        submitted(user.text.trim(), password.text)
    }
    function clear() {
        password.text = ""
        confirm.text = ""
        localError = ""
    }

    SettingsField {
        id: user
        objectName: "accountUser"
        Layout.preferredWidth: form.fieldWidth
        placeholderText: qsTr("User")
        text: form.presetUser
        maximumLength: 40
        onAccepted: password.forceActiveFocus()
    }
    SettingsField {
        id: password
        objectName: "accountPassword"
        Layout.preferredWidth: form.fieldWidth
        placeholderText: qsTr("Password")
        echoMode: TextInput.Password
        onAccepted: form.creating ? confirm.forceActiveFocus() : form.go()
    }
    SettingsField {
        id: confirm
        objectName: "accountConfirm"
        visible: form.creating
        Layout.preferredWidth: form.fieldWidth
        placeholderText: qsTr("Repeat the password")
        echoMode: TextInput.Password
        onAccepted: form.go()
    }
    RowLayout {
        spacing: 12
        SettingsButton {
            objectName: "accountGo"
            kind: "accent"
            text: form.buttonText
            enabled: !form.busy
            onClicked: form.go()
        }
        Label {
            objectName: "accountError"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSettings
            color: Theme.danger
            text: form.localError !== "" ? form.localError : form.error
            visible: text !== ""
        }
    }
}
