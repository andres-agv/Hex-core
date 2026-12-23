import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Un recuerdo en Configuración › Memoria: lo que dice, de dónde salió, y los
// botones para fijarlo, cambiarlo (también de apartado) u olvidarlo.
SettingRow {
    id: row
    required property var modelData
    property MemoryService memory: null
    // Los apartados de la ficha: `id` y `name`.
    property var sections: []
    property bool editing: false
    objectName: "settingsFact_" + modelData.id
    // Sus palabras: lo que escribió aquí o lo que dijo.
    readonly property string words: modelData.origin === "manual" ? modelData.sentence : modelData.quote
    belowOnly: editing
    title: words.charAt(0).toUpperCase() + words.slice(1)
    description: (modelData.origin === "manual" ? qsTr("Added by you")
           : modelData.origin === "explicit" ? qsTr("You asked to remember it")
           : qsTr("Noted while you talked"))
          + " · " + new Date(modelData.confirmedAt).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
          + (modelData.pinned ? " · " + qsTr("Pinned") : modelData.important ? " · " + qsTr("Important") : "")
          + (modelData.fits ? "" : " · " + qsTr("Doesn't fit: the model doesn't see it"))
    SettingsButton {
        objectName: "settingsFactPin"
        kind: "quiet"
        text: row.modelData.pinned ? qsTr("Unpin") : qsTr("Pin")
        onClicked: row.memory.setPinned(row.modelData.id, !row.modelData.pinned)
    }
    SettingsButton {
        objectName: "settingsFactEdit"
        kind: "quiet"
        text: qsTr("Edit")
        onClicked: {
            factText.text = row.words
            factImportant.on = row.modelData.important
            factSection.follow()
            row.editing = true
            factText.forceActiveFocus()
        }
    }
    SettingsButton {
        objectName: "settingsFactForget"
        kind: "quiet"
        text: qsTr("Forget")
        onClicked: row.memory.forget(row.modelData.id)
    }
    below: ColumnLayout {
        visible: row.editing
        Layout.fillWidth: true
        spacing: 8
        SettingsField {
            id: factText
            objectName: "settingsFactText"
            Layout.fillWidth: true
            maximumLength: 200
            onAccepted: factSave.clicked()
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            SettingsCombo {
                id: factSection
                objectName: "settingsFactSection"
                Layout.preferredWidth: 180
                model: row.sections
                textRole: "name"
                chosenIndex: Math.max(0, row.sections.findIndex(s => s.id === row.modelData.section))
            }
            HxSwitch {
                id: factImportant
                objectName: "settingsFactImportant"
                text: qsTr("Important")
                onClicked: on = !on
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Important")
                elide: Text.ElideRight
                font.pixelSize: Theme.fontSettings
                color: Theme.textSoft
            }
            SettingsButton {
                id: factSave
                objectName: "settingsFactSave"
                text: qsTr("Save")
                kind: "accent"
                enabled: factText.text.trim() !== ""
                onClicked: {
                    // Al guardar, la lista se rehace y esta fila se va.
                    row.memory.revise(row.modelData.id, factText.text.trim(),
                                      row.sections[factSection.currentIndex].id, factImportant.on)
                }
            }
            SettingsButton {
                text: qsTr("Cancel")
                onClicked: row.editing = false
            }
        }
    }
}
