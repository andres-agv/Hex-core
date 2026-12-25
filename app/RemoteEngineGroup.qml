import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Motor y modelo › Otro equipo: el modelo corre en la tarjeta de otro equipo
// de casa que presta su motor (`EngineLink`). Sin emparejar, buscarlo en la
// red (o dar su dirección, por Tailscale) y entrar con su cuenta, o crearla si
// aún no tiene; emparejado, cómo se llega a él y qué modelos suyos se usan.
ColumnLayout {
    id: group
    objectName: "remoteEngineGroup"
    required property AppSettings settings
    required property ChatSession chat
    // null si la aplicación no lo creó (pruebas).
    property EngineLink link: null
    property real fieldWidth: 380
    // El nombre de un modelo del otro equipo: el del catálogo, o el fichero.
    property var nameOf: file => file
    spacing: 14
    // El equipo elegido para entrar: {name, address, port, account}.
    property var chosen: null
    Connections {
        target: group.link
        function onPaired() {
            group.chosen = null
            accountForm.clear()
        }
    }

    readonly property var textModels: link ? link.models.filter(m => Helpers.converses(m.kind)) : []
    readonly property var imageModels: link ? link.models.filter(m => m.kind === "image") : []

    // Cada vez que se enseña: sin emparejar, busca; emparejado, pregunta otra
    // vez qué modelos tiene (puede haber bajado uno desde la última vez).
    function look() {
        if (!link || !visible)
            return
        if (!settings.remotePaired) {
            if (!link.searching)
                link.discover()
        } else if (link.modelsState !== "loading") {
            link.refreshModels()
        }
    }
    Component.onCompleted: look()
    onVisibleChanged: look()

    SettingsGroup {
        Layout.fillWidth: true
        title: qsTr("The other computer")
        // Emparejado: con quién y por dónde llega.
        SettingRow {
            visible: group.settings.remotePaired
            title: group.settings.remoteName
            descriptionName: "remoteEngineState"
            description: !group.link ? ""
                : group.link.modelsState === "loading" ? qsTr("Asking…")
                : group.link.modelsState === "error" ? group.link.modelsError
                : group.link.via === "tailscale" ? qsTr("Reached through Tailscale.")
                : group.link.via === "lan" ? qsTr("Reached through the home network.")
                : ""
            descriptionColor: group.link && group.link.modelsState === "error" ? Theme.danger : Theme.textMuted
            SettingsButton {
                objectName: "remoteEngineRefresh"
                text: qsTr("Check again")
                enabled: group.link !== null && group.link.modelsState !== "loading"
                onClicked: group.link.refreshModels()
            }
            SettingsButton {
                objectName: "remoteEngineForget"
                kind: "quiet"
                text: qsTr("Forget")
                onClicked: group.settings.forgetRemoteServer()
            }
        }
        // Sin emparejar: los que contestan en casa.
        SettingRow {
            visible: !group.settings.remotePaired
            title: qsTr("Computers at home")
            descriptionName: "remoteEngineSearch"
            description: !group.link ? qsTr("Not available in this window.")
                : group.link.searching ? qsTr("Looking on the home network…")
                : group.link.servers.length === 0 ? qsTr("None found. On the computer with the graphics card, turn on Settings › External access › Lend the engine, and look again.")
                : qsTr("Choose the one to use.")
            SettingsButton {
                objectName: "remoteEngineDiscover"
                text: qsTr("Look again")
                enabled: group.link !== null && !group.link.searching
                onClicked: group.link.discover()
            }
        }
        Repeater {
            model: !group.settings.remotePaired && group.link ? group.link.servers : []
            SettingRow {
                required property var modelData
                objectName: "remoteServer_" + modelData.address
                title: modelData.name
                description: modelData.address
                SettingsButton {
                    objectName: "remoteEnginePair"
                    kind: group.chosen && group.chosen.address === modelData.address ? "plain" : "accent"
                    text: qsTr("Use")
                    enabled: !group.link.pairing
                    onClicked: group.chosen = modelData
                }
            }
        }
        // Por Tailscale (o si la búsqueda no lo encuentra): su dirección a mano.
        SettingRow {
            visible: !group.settings.remotePaired && group.link !== null
            title: qsTr("By its address")
            description: qsTr("Through Tailscale, or if it does not show up: its address, for example 100.64.1.2.")
            SettingsField {
                id: manualAddress
                objectName: "remoteEngineAddress"
                Layout.preferredWidth: 200
                placeholderText: "100.64.1.2"
                onAccepted: manualUse.clicked()
            }
            SettingsButton {
                id: manualUse
                objectName: "remoteEngineAddressUse"
                text: qsTr("Use")
                enabled: manualAddress.text.trim() !== ""
                onClicked: {
                    const address = manualAddress.text.trim()
                    group.chosen = { name: address, address: address, port: 0, account: true }
                }
            }
        }
        // Entrar en el elegido con su cuenta, o crearla si aún no tiene.
        SettingRow {
            visible: !group.settings.remotePaired && group.chosen !== null
            title: group.chosen ? group.chosen.name : ""
            descriptionName: "remoteEngineLoginNote"
            description: !group.chosen ? ""
                : group.chosen.account ? qsTr("Sign in with the account of that Hex.")
                : qsTr("That Hex has no account yet. Create it here: your phone and your other computers will sign in with it.")
            below: AccountForm {
                id: accountForm
                objectName: "remoteEngineLogin"
                Layout.topMargin: 6
                creating: group.chosen !== null && !group.chosen.account
                busy: group.link !== null && group.link.pairing
                error: group.link ? group.link.pairError : ""
                onSubmitted: (user, password) => group.link.pair(group.chosen.address, group.chosen.port,
                                                                 user, password, creating)
            }
        }
        SettingRow {
            visible: group.link !== null && group.link.pairError !== "" && !group.settings.remotePaired && group.chosen === null
            descriptionName: "remoteEnginePairError"
            description: group.link ? group.link.pairError : ""
            descriptionColor: Theme.danger
        }
    }

    SettingsGroup {
        Layout.fillWidth: true
        visible: group.settings.remotePaired
        title: qsTr("Its models")
        SettingRow {
            title: qsTr("Chat model")
            descriptionName: "remoteChatModelNote"
            description: group.link && group.link.modelsState === "ok" && !group.link.serverHasEngine
                ? qsTr("That computer has no engine installed.")
                : group.textModels.length === 0 ? qsTr("It has no chat models, or it has not answered yet.")
                : qsTr("Changing it reloads the model on the other computer.")
            SettingsCombo {
                objectName: "remoteChatModel"
                Layout.preferredWidth: group.fieldWidth
                readonly property var choices: group.textModels.map(m => ({ file: m.file, label: group.nameOf(m.file) }))
                model: choices
                textRole: "label"
                valueRole: "file"
                displayText: currentIndex < 0 ? qsTr("Choose a model") : currentText
                chosenIndex: choices.findIndex(c => c.file === group.settings.remoteModel)
                enabled: group.chat.state !== ChatSession.Generating
                onActivated: index => {
                    group.settings.setRemoteModel(choices[index].file)
                    follow()
                }
            }
        }
        SettingRow {
            title: qsTr("Image model")
            description: qsTr("Also on the other computer. To create an image, the chat model is released there first and loaded again afterwards.")
            SettingsCombo {
                objectName: "remoteImageModel"
                Layout.preferredWidth: group.fieldWidth
                readonly property var choices: [{ file: "", label: qsTr("None") }]
                    .concat(group.imageModels.map(m => ({ file: m.file, label: group.nameOf(m.file) })))
                model: choices
                textRole: "label"
                valueRole: "file"
                chosenIndex: Math.max(0, choices.findIndex(c => c.file === group.settings.remoteImageModel))
                enabled: !group.chat.imageWorking
                onActivated: index => {
                    group.settings.setRemoteImageModel(choices[index].file)
                    follow()
                }
            }
        }
    }
}
