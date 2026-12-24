import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Memoria: encenderla o apagarla, añadir algo a mano y la ficha
// de la persona por apartados (cada recuerdo, en `MemoryFactRow`).
SettingsPage {
    id: page
    objectName: "memoryPage"
    required property AppSettings settings
    // null si no se pudo abrir memory.db.
    property MemoryService memory: null
    readonly property var facts: memory ? memory.facts : []
    // Los apartados de la ficha; `hint`, lo que se lee cuando está vacío.
    readonly property var sections: [
        { id: "about", name: qsTr("Who you are"), hint: qsTr("Your name, your family, your work, your health…") },
        { id: "habits", name: qsTr("Habits"), hint: qsTr("What you usually do and how you like things done.") },
        { id: "likes", name: qsTr("You like"), hint: qsTr("What you enjoy.") },
        { id: "dislikes", name: qsTr("You don't like"), hint: qsTr("What you would rather avoid.") },
        { id: "", name: qsTr("Other things"), hint: "" }
    ]
    // Encima de los apartados: no es uno de ellos, cada recuerdo tiene además el suyo.
    readonly property var priority: ({ id: "priority", name: qsTr("Priority"),
        hint: qsTr("What matters most to you now. Hex sees it when what you say has to do with it, before the rest.") })
    // Quién es va siempre, prioritario o no: se queda en su sitio.
    function placeOf(fact) { return fact.priority && !fact.always ? "priority" : fact.section }

    HxDialog {
        id: confirmForgetAll
        objectName: "confirmForgetAll"
        parent: Overlay.overlay
        title: qsTr("Forget everything")
        modal: true
        anchors.centerIn: parent
        width: Math.max(280, Math.min(440, (parent ? parent.width : 480) - 48))
        contentItem: Label {
            text: qsTr("Forget everything Hex remembers about you? This cannot be undone. Your conversations stay, but it will no longer search what was said in them until now.")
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
        text: qsTr("What Hex remembers about you between conversations. It notes what seems worth it while you talk, always with your own words, and also what you ask it to remember or write here. It forgets it when you say so (“forget about my dog”). When you refer to something you talked about before, it can also search your earlier conversations. It is kept only on this computer.")
    }
    SettingsGroup {
        title: qsTr("Memory")
        SettingRow {
            title: qsTr("Remember between conversations")
            descriptionName: "settingsMemoryState"
            description: !page.memory ? qsTr("The memory could not be opened on this computer.")
                       : page.settings.memoryEnabled ? qsTr("New conversations start knowing who you are.")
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
    // La ficha: arriba, el resumen; debajo, cada apartado en su tarjeta.
    SettingsGroup {
        title: qsTr("Your profile")
        actions: SettingsButton {
            objectName: "settingsMemoryForgetAll"
            visible: page.facts.length > 0
            text: qsTr("Forget everything")
            onClicked: confirmForgetAll.open()
        }
        SettingRow {
            descriptionName: page.facts.length === 0 ? "settingsMemoryEmpty" : "settingsMemoryCount"
            description: page.facts.length === 0
                         ? qsTr("Nothing yet. It fills in as you talk, and you can also add things yourself.")
                         : page.facts.length === 1 ? qsTr("It remembers one thing about you.")
                         : qsTr("It remembers %1 things about you.").arg(page.facts.length)
        }
        SettingRow {
            visible: page.facts.some(fact => !fact.fits)
            descriptionName: "settingsMemoryFull"
            description: qsTr("Your name, your health and how you like to be answered go into every conversation. The rest it only sees when you bring it up, the priority ones first.")
        }
    }
    Repeater {
        objectName: "settingsMemoryList"
        model: [page.priority].concat(page.sections)
        SettingsGroup {
            id: sectionGroup
            required property var modelData
            readonly property var facts: page.facts.filter(fact => page.placeOf(fact) === modelData.id)
            objectName: "settingsMemorySection_" + modelData.id
            title: modelData.name
            // Lo que no es de ningún apartado, solo si lo hay.
            visible: facts.length > 0 || modelData.hint !== ""
            SettingRow {
                visible: sectionGroup.facts.length === 0
                description: sectionGroup.modelData.hint
                descriptionColor: Theme.textDim
            }
            Repeater {
                model: sectionGroup.facts
                MemoryFactRow {
                    memory: page.memory
                    sections: page.sections
                }
            }
        }
    }
}
