import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Qué hace un video con su foto: empezar en ella tal cual o llevar lo que sale
// (una persona, un animal, un objeto) a otra escena, que se ve antes de animarla.
ColumnLayout {
    id: start
    // Se eligió la otra escena.
    property bool scene: false
    // No hay con qué hacerla: falta un modelo de imagen que parta de fotos.
    property bool missing: false
    property bool canDownload: true
    signal chosen(bool scene)
    signal modelsRequested()
    spacing: 2

    component Choice: AbstractButton {
        id: choice
        property string detail: ""
        Layout.fillWidth: true
        implicitHeight: words.implicitHeight + 12
        Accessible.role: Accessible.RadioButton
        Accessible.name: text
        Accessible.checked: checked
        background: Rectangle {
            radius: 8
            color: choice.hovered ? Theme.surface : "transparent"
        }
        contentItem: Item {
            Rectangle {
                x: 6
                y: 7
                width: 15
                height: 15
                radius: 7.5
                color: "transparent"
                border.width: choice.checked ? 4.5 : 1.5
                border.color: choice.checked ? Theme.accent : Theme.textDim
            }
            Column {
                id: words
                x: 30
                y: 6
                width: parent.width - 36
                spacing: 1
                Label {
                    width: parent.width
                    text: choice.text
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSettings
                    color: choice.checked || choice.hovered ? Theme.text : Theme.textSoft
                }
                Label {
                    width: parent.width
                    text: choice.detail
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textDim
                }
            }
        }
    }

    Choice {
        objectName: "studioStartPhoto"
        text: qsTr("Start in this photo")
        detail: qsTr("The video begins with it, as it is.")
        checked: !start.scene
        onClicked: start.chosen(false)
    }
    Choice {
        objectName: "studioStartScene"
        text: qsTr("Take it to another scene")
        detail: qsTr("What is in the photo, in the place you write. You see it before animating it.")
        checked: start.scene
        onClicked: start.chosen(true)
    }
    ColumnLayout {
        visible: start.scene && start.missing
        Layout.fillWidth: true
        Layout.leftMargin: 30
        Layout.topMargin: 4
        spacing: 7
        Label {
            objectName: "studioSceneMissing"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("This needs an image model that starts from photos, and there is none here.")
            font.pixelSize: Theme.fontSmall
            color: Theme.textSoft
        }
        SettingsButton {
            objectName: "studioSceneModels"
            visible: start.canDownload
            text: qsTr("See the image models")
            onClicked: start.modelsRequested()
        }
    }
}
