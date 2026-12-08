import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Memoria: encenderla o apagarla, añadir algo a mano y ver,
// editar u olvidar lo que recuerda (también todo de una vez).
SettingsPage {
    id: page
    objectName: "memoryPage"
    required property AppSettings settings
    // null si no se pudo abrir memory.db.
    property MemoryService memory: null

    HxDialog {
        id: confirmForgetAll
        objectName: "confirmForgetAll"
        parent: Overlay.overlay
        title: qsTr("Forget everything")
        modal: true
        anchors.centerIn: parent
        width: Math.max(280, Math.min(440, (parent ? parent.width : 480) - 48))
        contentItem: Label {
            text: qsTr("Forget everything Hex remembers about you? This cannot be undone. Your conversations are not touched.")
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            HxButton {
                objectName: "confirmForgetAllButton"
                text: qsTr("Forget everything")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    if (page.memory) page.memory.forgetAll()
                    confirmForgetAll.close()
                }
            }
            HxButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirmForgetAll.close()
            }
        }
    }

    SettingsNote {
        Layout.fillWidth: true
        leftPadding: 2
        text: qsTr("What Hex remembers about you between conversations. It saves something when you ask it to (“remember that…”) or when you write it here. It is kept only on this computer.")
    }
    SettingsGroup {
        title: qsTr("Memory")
        SettingRow {
            title: qsTr("Remember between conversations")
            descriptionName: "settingsMemoryState"
            description: !page.memory ? qsTr("The memory could not be opened on this computer.")
                       : page.settings.memoryEnabled ? qsTr("New conversations start with what it remembers.")
                       : qsTr("It does not use or save anything. What it already remembers is kept.")
            descriptionColor: !page.memory ? Theme.danger : Theme.textMuted
            SegmentBar {
                objectName: "settingsMemoryPill"
                enabled: page.memory !== null
                Segment {
                    objectName: "settingsMemoryOn"
                    text: qsTr("On")
                    checked: page.settings.memoryEnabled
                    onClicked: page.settings.memoryEnabled = true
                }
                Segment {
                    objectName: "settingsMemoryOff"
                    text: qsTr("Turned off")
                    checked: !page.settings.memoryEnabled
                    onClicked: page.settings.memoryEnabled = false
                }
            }
        }
        SettingRow {
            title: qsTr("Add something")
            description: qsTr("One sentence about you, as you would say it.")
            below: RowLayout {
                Layout.fillWidth: true
                SettingsField {
                    id: memoryNew
                    objectName: "settingsMemoryNew"
                    Layout.fillWidth: true
                    maximumLength: 200
                    enabled: page.memory !== null
                    placeholderText: qsTr("For example: I am vegetarian")
                    onAccepted: memoryAdd.clicked()
                }
                SettingsButton {
                    id: memoryAdd
                    objectName: "settingsMemoryAdd"
                    text: qsTr("Add")
                    enabled: page.memory !== null && memoryNew.text.trim() !== ""
                    onClicked: {
                        if (page.memory.add(memoryNew.text.trim()))
                            memoryNew.text = ""
                    }
                }
            }
        }
    }
    SettingsGroup {
        title: qsTr("What it remembers")
        actions: SettingsButton {
            objectName: "settingsMemoryForgetAll"
            visible: page.memory !== null && page.memory.facts.length > 0
            text: qsTr("Forget everything")
            onClicked: confirmForgetAll.open()
        }
        SettingRow {
            visible: !page.memory || page.memory.facts.length === 0
            descriptionName: "settingsMemoryEmpty"
            description: qsTr("Nothing yet.")
        }
        Repeater {
            objectName: "settingsMemoryList"
            model: page.memory ? page.memory.facts : []
            SettingRow {
                id: factRow
                required property var modelData
                property bool editing: false
                objectName: "settingsFact_" + modelData.id
                // Sus palabras: lo que escribió aquí o lo que dijo al pedirlo (la
                // frase guardada va en inglés, para el modelo).
                readonly property string words: modelData.origin === "manual" ? modelData.sentence : modelData.quote
                title: editing ? "" : words.charAt(0).toUpperCase() + words.slice(1)
                description: editing ? ""
                    : (modelData.origin === "manual" ? qsTr("Added by you") : qsTr("You asked to remember it"))
                      + " · " + new Date(modelData.confirmedAt).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
                SettingsButton {
                    visible: !factRow.editing
                    kind: "quiet"
                    text: qsTr("Edit")
                    onClicked: {
                        factEdit.text = factRow.words
                        factRow.editing = true
                        factEdit.forceActiveFocus()
                    }
                }
                SettingsButton {
                    visible: !factRow.editing
                    objectName: "settingsFactForget"
                    kind: "quiet"
                    text: qsTr("Forget")
                    onClicked: page.memory.forget(factRow.modelData.id)
                }
                below: RowLayout {
                    visible: factRow.editing
                    Layout.fillWidth: true
                    SettingsField {
                        id: factEdit
                        Layout.fillWidth: true
                        maximumLength: 200
                        onAccepted: factSave.clicked()
                    }
                    SettingsButton {
                        id: factSave
                        text: qsTr("Save")
                        kind: "accent"
                        enabled: factEdit.text.trim() !== ""
                        onClicked: {
                            if (page.memory.edit(factRow.modelData.id, factEdit.text.trim()))
                                factRow.editing = false
                        }
                    }
                    SettingsButton {
                        text: qsTr("Cancel")
                        onClicked: factRow.editing = false
                    }
                }
            }
        }
    }
}
