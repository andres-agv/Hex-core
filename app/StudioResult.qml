import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// El lado derecho del Estudio: lo que se pidió, el resultado que se mira
// (`StudioStage`), lo que se puede hacer con él y sus variantes.
ColumnLayout {
    id: view
    required property StudioState studio
    required property FileActions fileActions
    // Poco sitio: sin las medidas junto al título. Lo dice quien lo coloca, no su
    // propio ancho, que depende de lo que se enseñe.
    property bool compact: false
    readonly property var request: studio.request
    readonly property var result: studio.result
    readonly property bool video: request !== null && request.kind === "video"
    // La imagen de la que partirá un video, hecha con lo que salía en una foto.
    readonly property bool scene: request !== null && request.form.scene === true
    readonly property bool done: result !== null && result.state === "done"
    // Cómo acabó lo último que se guardó.
    property string note: ""
    onResultChanged: if (!result || result.id !== noted) note = ""
    property double noted: 0
    spacing: 14

    // Con otra imagen como punto de partida: se copia y se llena el formulario.
    function startFrom(kind, slot) {
        const name = studio.service.importPicture(result.path)
        if (name !== "")
            studio.fillRequested(kind, slot === "firstFrame" ? { firstFrame: name } : { references: [name] })
    }

    // Una escena ya tiene el video pedido: sus palabras, su duración y su calidad.
    function animateScene() {
        const name = studio.service.importPicture(result.path)
        if (name !== "")
            studio.animateRequested(Object.assign({}, request.form,
                                                  { firstFrame: name, references: [], scene: false, aspect: "" }))
    }

    FileDialog {
        id: saveDialog
        title: view.video ? qsTr("Save the video") : qsTr("Save the image")
        fileMode: FileDialog.SaveFile
        onAccepted: {
            const why = view.studio.service.saveCopy(view.result.id, selectedFile)
            view.noted = view.result.id
            view.note = why === "" ? qsTr("Saved to %1").arg(decodeURIComponent(selectedFile.toString().replace(/^file:\/{2,3}/, "")))
                                   : qsTr("Could not save: %1").arg(why)
        }
        function ask() {
            currentFolder = StandardPaths.writableLocation(view.video ? StandardPaths.MoviesLocation : StandardPaths.PicturesLocation)
            selectedFile = currentFolder + "/" + encodeURIComponent(view.result.path.split(/[\\/]/).pop())
            open()
        }
    }
    ImageViewer {
        id: viewer
        objectName: "studioViewer"
        fileActions: view.fileActions
    }
    HxDialog {
        id: confirm
        objectName: "studioConfirmDelete"
        parent: Overlay.overlay
        property double requestId: 0
        property double resultId: 0
        title: resultId !== 0 ? qsTr("Delete this result") : qsTr("Delete this request")
        anchors.centerIn: parent
        width: Math.min(420, (parent ? parent.width : 468) - 48)
        Label {
            width: confirm.availableWidth
            text: confirm.resultId !== 0 ? qsTr("Its file is deleted from this computer. This cannot be undone.")
                                         : qsTr("The request and everything made with it are deleted from this computer. This cannot be undone.")
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            HxButton {
                objectName: "studioConfirmDeleteButton"
                text: qsTr("Delete")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    confirm.close()
                    if (view.studio.requestId === confirm.requestId)
                        stage.release()
                    // En la vuelta siguiente: el reproductor ya soltó el fichero.
                    later.start()
                }
            }
            HxButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirm.close()
            }
        }
        Timer {
            id: later
            interval: 150
            onTriggered: {
                if (confirm.resultId !== 0)
                    view.studio.service.removeResult(confirm.resultId)
                else
                    view.studio.service.removeRequest(confirm.requestId)
            }
        }
    }
    Connections {
        target: view.studio
        function onDeleteRequested(requestId, resultId) {
            confirm.requestId = requestId
            confirm.resultId = resultId
            confirm.open()
        }
    }

    // ---- Lo que se pidió ----
    RowLayout {
        visible: view.request !== null
        Layout.fillWidth: true
        spacing: 10
        Label {
            objectName: "studioTitle"
            Layout.fillWidth: true
            text: view.request ? view.request.form.prompt.replace(/\s+/g, " ") : ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Theme.fontChat
            color: Theme.text
        }
        Label {
            objectName: "studioFacts"
            visible: !view.compact
            readonly property var facts: !view.done ? [] : [
                view.video ? view.studio.duration(view.result) : "",
                view.result.width + " × " + view.result.height,
                qsTr("seed %1").arg(view.result.seed)]
            text: facts.filter(fact => fact !== "").join(" · ")
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
        }
        SettingsButton {
            objectName: "studioReuse"
            text: qsTr("Request")
            hint: qsTr("Put this request in the form, to change something and repeat it")
            onClicked: {
                const form = Object.assign({}, view.request.form)
                view.studio.fillRequested(view.request.kind, form)
            }
        }
    }

    StudioStage {
        id: stage
        Layout.fillWidth: true
        Layout.fillHeight: true
        studio: view.studio
        request: view.request
        result: view.result
        onEnlarged: viewer.show({ url: Helpers.localFile(view.result.path), seed: view.result.seed,
                                  transparent: view.request.form.transparent === true })
    }

    // ---- Lo que se puede hacer con él ----
    Item {
        visible: view.request !== null
        Layout.fillWidth: true
        Layout.preferredHeight: actions.implicitHeight
        Flow {
            id: actions
            anchors.horizontalCenter: parent.horizontalCenter
            // En una fila si caben; si no, en las que hagan falta.
            width: Math.min(parent.width, 1 + [animate, another, reference, save, remove]
                .reduce((sum, button) => button.visible ? sum + button.implicitWidth + spacing : sum, -spacing))
            spacing: 8
            SettingsButton {
                id: animate
                objectName: "studioAnimate"
                // Solo si algún modelo de video sabe partir de una imagen.
                visible: view.done && !view.video && view.studio.photoModel !== ""
                text: qsTr("Animate")
                hint: view.scene ? qsTr("Generate the video, starting from this scene") : qsTr("Use this image as the first frame of a video")
                enabled: !view.scene || !view.studio.chatBusy
                onClicked: view.scene ? view.animateScene() : view.startFrom("video", "firstFrame")
            }
            SettingsButton {
                id: another
                objectName: "studioAnotherScene"
                visible: view.done && view.scene
                text: qsTr("Another one")
                hint: qsTr("The same scene again, with another result")
                enabled: !view.studio.chatBusy
                onClicked: {
                    const id = view.studio.service.addVariant(view.request.id)
                    if (id !== 0)
                        view.studio.resultId = id
                }
            }
            SettingsButton {
                id: reference
                objectName: "studioReference"
                visible: view.done && !view.video
                text: qsTr("Start from it")
                hint: qsTr("Use this image as the starting picture of another one")
                onClicked: view.startFrom("image", "references")
            }
            SettingsButton {
                id: save
                objectName: "studioSave"
                visible: view.done
                text: qsTr("Save…")
                onClicked: saveDialog.ask()
            }
            SettingsButton {
                id: remove
                objectName: "studioDelete"
                visible: view.result !== null && view.result.state !== "running"
                text: qsTr("Delete")
                onClicked: view.studio.deleteRequested(view.request.id, view.result.id)
            }
        }
    }
    Label {
        objectName: "studioNote"
        visible: text !== ""
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideMiddle
        text: view.note
        font.pixelSize: Theme.fontSmall
        color: Theme.textMuted
    }

    // ---- Las variantes ----
    RowLayout {
        visible: view.request !== null
        Layout.fillWidth: true
        spacing: 10
        Label {
            text: qsTr("Variants")
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
        }
        ListView {
            id: variants
            objectName: "studioVariants"
            Layout.fillWidth: true
            Layout.preferredHeight: 58
            orientation: ListView.Horizontal
            clip: true
            spacing: 8
            model: view.request ? view.request.results : []
            delegate: AbstractButton {
                id: variant
                required property var modelData
                required property int index
                readonly property bool shown: view.result !== null && view.result.id === modelData.id
                objectName: "studioVariant"
                width: view.video ? 100 : 58
                height: 58
                Accessible.name: qsTr("Variant %1").arg(index + 1)
                ToolTip.text: modelData.state === "done" ? qsTr("Seed %1").arg(modelData.seed) : view.studio.stateText(modelData)
                ToolTip.visible: hovered
                ToolTip.delay: 600
                onClicked: view.studio.resultId = modelData.id
                background: Rectangle {
                    radius: 9
                    color: "transparent"
                    border.width: variant.shown ? 2 : 1
                    border.color: variant.shown ? Theme.accent : Theme.hairline
                }
                contentItem: Item {
                    StudioThumb {
                        anchors.fill: parent
                        anchors.margins: 3
                        video: view.video
                        path: variant.modelData.state === "done" ? variant.modelData.path : ""
                    }
                    HxIcon {
                        visible: variant.modelData.state !== "done"
                        anchors.centerIn: parent
                        name: variant.modelData.state === "failed" ? "circle-x"
                            : variant.modelData.state === "stopped" ? "x"
                            : variant.modelData.state === "running" ? "refresh-cw" : "pause"
                        tone: variant.modelData.state === "failed" ? Theme.danger
                            : variant.modelData.state === "running" ? Theme.accent : Theme.textDim
                        RotationAnimation on rotation {
                            running: variant.modelData.state === "running" && view.visible
                            from: 0
                            to: 360
                            duration: 2400
                            loops: Animation.Infinite
                        }
                    }
                }
            }
            footer: Item {
                width: 66
                height: 58
                AbstractButton {
                    id: more
                    objectName: "studioAddVariant"
                    x: 8
                    width: 58
                    height: 58
                    enabled: !view.studio.chatBusy
                    Accessible.name: qsTr("Another variant")
                    ToolTip.text: qsTr("Another variant: the same request with another seed")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    onClicked: view.studio.service.addVariant(view.request.id)
                    background: Rectangle {
                        radius: 9
                        color: more.hovered ? Theme.surface : "transparent"
                        border.width: 1
                        border.color: Theme.hairline
                    }
                    contentItem: Item {
                        HxIcon {
                            anchors.centerIn: parent
                            name: "plus"
                            tone: more.enabled ? Theme.textSoft : Theme.textDim
                        }
                    }
                }
            }
        }
    }
}
