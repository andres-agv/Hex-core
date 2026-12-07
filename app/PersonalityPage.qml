import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Personalidad: cómo quiere la persona que sea el asistente.
// Se aplica desde la conversación nueva siguiente (va al principio del prompt).
SettingsPage {
    id: page
    objectName: "personalityPage"
    required property AppSettings settings

    SettingsNote {
        Layout.fillWidth: true
        leftPadding: 2
        text: qsTr("How you want the assistant to be. It goes at the start of every conversation; changes apply from the next new conversation.")
    }
    SettingsGroup {
        title: qsTr("The assistant")
        SettingRow {
            title: qsTr("Its name")
            description: qsTr("Empty: it has no name of its own.")
            SettingsField {
                objectName: "settingsAssistantName"
                Layout.preferredWidth: Math.min(260, page.columnWidth * 0.4)
                maximumLength: 40
                placeholderText: qsTr("For example, Hex")
                text: page.settings.assistantName
                onEditingFinished: page.settings.assistantName = text.trim()
            }
        }
        SettingRow {
            title: qsTr("What to call you")
            description: qsTr("Empty: it does not use a name for you.")
            SettingsField {
                objectName: "settingsUserName"
                Layout.preferredWidth: Math.min(260, page.columnWidth * 0.4)
                maximumLength: 40
                placeholderText: qsTr("Your name")
                text: page.settings.userName
                onEditingFinished: page.settings.userName = text.trim()
            }
        }
        SettingRow {
            title: qsTr("Tone")
            description: page.settings.assistantTone === "warm" ? qsTr("Friendly and close, without overdoing it.")
                       : page.settings.assistantTone === "formal" ? qsTr("Polite and careful.")
                       : page.settings.assistantTone === "direct" ? qsTr("Brief and to the point.")
                       : qsTr("The model's own way of speaking.")
            SegmentBar {
                objectName: "settingsTonePill"
                Repeater {
                    model: [
                        { id: "neutral", name: qsTr("Neutral") },
                        { id: "warm", name: qsTr("Warm") },
                        { id: "formal", name: qsTr("Formal") },
                        { id: "direct", name: qsTr("Direct") }
                    ]
                    Segment {
                        required property var modelData
                        objectName: "settingsTone_" + modelData.id
                        text: modelData.name
                        checked: page.settings.assistantTone === modelData.id
                        onClicked: page.settings.assistantTone = modelData.id
                    }
                }
            }
        }
    }
    SettingsGroup {
        title: qsTr("Your instructions")
        SettingRow {
            description: qsTr("Anything else you want it to keep in mind, in your own words: how long the answers should be, what to avoid, what you work on.")
            below: [
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(110, instructionsArea.implicitHeight + 4)
                    radius: Theme.radius
                    color: Theme.window
                    border.width: 1
                    border.color: instructionsArea.activeFocus ? Theme.accent : Theme.hairline
                    TextArea {
                        id: instructionsArea
                        objectName: "settingsInstructions"
                        anchors.fill: parent
                        wrapMode: TextEdit.Wrap
                        font.pixelSize: Theme.fontSettings
                        color: Theme.text
                        placeholderText: qsTr("For example: answer briefly unless I ask for detail.")
                        placeholderTextColor: Theme.textDim
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                        background: null
                        text: page.settings.assistantInstructions
                        onTextChanged: if (length > 1500) remove(1500, length)
                    }
                },
                RowLayout {
                    Layout.fillWidth: true
                    SettingsNote {
                        objectName: "settingsInstructionsCount"
                        Layout.fillWidth: true
                        text: qsTr("%1 of %2 characters").arg(instructionsArea.length).arg(1500)
                            + (instructionsArea.text !== page.settings.assistantInstructions ? " · " + qsTr("not saved") : "")
                    }
                    SettingsButton {
                        objectName: "settingsInstructionsSave"
                        text: qsTr("Save")
                        kind: "accent"
                        enabled: instructionsArea.text !== page.settings.assistantInstructions
                        onClicked: page.settings.assistantInstructions = instructionsArea.text.trim()
                    }
                }
            ]
        }
    }
}
