import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Motor y modelo: el motor, los modelos que se cargan (texto e
// imagen), el contexto, los modelos bajados y cuándo soltar el modelo.
//
// Motor, modelo y contexto se editan en borrador y se aplican juntos con su
// botón, porque recargan el modelo. Lo demás se aplica según se cambia.
SettingsPage {
    id: page
    required property ChatSession chat
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engineManager
    // El motor de otro equipo; null si la aplicación no lo creó (pruebas).
    property EngineLink engineLink: null
    readonly property bool remoteMode: settings.remoteEngine
    // El nombre de un modelo, como en la cabecera del chat.
    property var nameOf: file => file
    // El nombre del modelo cargado, como lo enseña la cabecera del chat.
    property string loadedModelName: ""
    // Y el de imagen elegido, para la tarjeta de arriba.
    property string imageModelName: ""
    // Sobre qué se centran los diálogos: la vista de los ajustes entera.
    property Item dialogParent: page
    // Pide abrir el catálogo en la pestaña de ese tipo («text» o «image»).
    signal catalogRequested(string kind)

    property bool draftAuto: true
    // Motor, modelo y contexto se escriben a la vez con «Guardar y recargar»:
    // si lo de la pantalla no es lo guardado, se avisa, que si no se pierde.
    // Por qué no se guardó el modelo de chat (un modelo de imagen, por ejemplo).
    property string chatModelError: ""
    // Las rutas se comparan como las guarda Settings: «\» y «/» valen lo mismo
    // (las de la carpeta de modelos llegan con «\» y se guardan con «/»).
    function sameSetting(typed, saved) {
        const clean = p => String(p).trim().replace(/\\/g, "/").toLowerCase()
        return clean(typed) === clean(saved)
    }
    readonly property bool engineUnsaved: !sameSetting(runtimeField.text, settings.runtimePath)
        || !sameSetting(modelField.text, settings.modelPath)
        || draftAuto !== (settings.contextTokens === 0)
        || (!draftAuto && contextBox.value !== settings.contextTokens)

    // Vuelve a poner en pantalla lo guardado (al abrir los ajustes).
    function load() {
        chatModelError = ""
        runtimeField.text = settings.runtimePath
        modelField.text = settings.modelPath
        // Las rutas largas se ven por su principio.
        runtimeField.cursorPosition = 0
        modelField.cursorPosition = 0
        draftAuto = settings.contextTokens === 0
        contextBox.value = settings.contextTokens > 0 ? settings.contextTokens : 8192
    }
    Component.onCompleted: load()

    // Un motor recién instalado cambia los ajustes: el campo lo sigue.
    Connections {
        target: page.settings
        function onEngineChanged() {
            runtimeField.text = page.settings.runtimePath
            modelField.text = page.settings.modelPath
        }
    }

    property string modelsNote: ""
    // La pestaña de los modelos bajados: «text» (modelos de chat), «image» o «video».
    // Uno de la carpeta que el catálogo no conoce es de texto.
    property string installedKind: "text"
    readonly property var libraryInstalled: models.installed.filter(m => (Helpers.converses(m.kind) ? "text" : m.kind) === installedKind)
    // Los modelos de imagen que hay en la carpeta, para elegir uno.
    readonly property var imageModels: models.installed.filter(m => m.kind === "image")
    // Y los de texto, para el modelo de chat.
    readonly property var textModels: models.installed.filter(m => Helpers.converses(m.kind))
    readonly property bool spanish: Helpers.spanish(settings.language)

    // El nombre de un modelo de la carpeta: el del catálogo, sin la variante
    // (que distingue la línea de abajo, con el fichero), o el fichero.
    function installedName(m) {
        return m.catalogName === "" ? m.file : m.catalogName
    }
    // El elegido para lo que hace un modelo de ese tipo.
    function chosenOf(kind) {
        return kind === "image" ? settings.imageModelPath
             : kind === "video" ? settings.studioVideoModel : settings.modelPath
    }
    // Carga ese modelo con el motor y el contexto de ahora. Uno de imagen o de
    // video no se carga: queda elegido para el chat o para el Estudio.
    function useModel(path) {
        modelsNote = ""
        if (models.kindOf(path) === "image") {
            settings.imageModelPath = path
            return
        }
        if (models.kindOf(path) === "video") {
            settings.studioVideoModel = path
            return
        }
        if (settings.runtimePath === "") {
            modelsNote = qsTr("Choose the engine first, in Engine and model.")
            return
        }
        settings.setEngine(settings.runtimePath, path, settings.contextTokens)
    }

    FolderDialog {
        id: modelsFolderDialog
        title: qsTr("Choose the models folder")
        onAccepted: page.settings.modelsFolder = page.settings.localPath(selectedFolder)
    }
    HxDialog {
        id: confirmModelDelete
        objectName: "confirmModelDelete"
        property string file: ""
        parent: page.dialogParent
        title: qsTr("Delete model")
        modal: true
        anchors.centerIn: parent
        width: Math.max(280, Math.min(440, (parent ? parent.width : 480) - 48))
        contentItem: Label {
            text: qsTr("Delete “%1” from the models folder? To use it again it will have to be downloaded again.").arg(confirmModelDelete.file)
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            HxButton {
                objectName: "confirmModelDeleteButton"
                text: qsTr("Delete")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    page.modelsNote = page.models.remove(confirmModelDelete.file)
                    confirmModelDelete.close()
                }
            }
            HxButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirmModelDelete.close()
            }
        }
    }
    FileDialog {
        id: runtimeDialog
        title: qsTr("Choose the engine")
        onAccepted: runtimeField.text = page.settings.localPath(selectedFile)
    }
    FileDialog {
        id: modelDialog
        title: qsTr("Choose the model")
        nameFilters: [qsTr("HNF models") + " (*.hnf)", qsTr("All files") + " (*)"]
        onAccepted: modelField.text = page.settings.localPath(selectedFile)
    }

    // Dónde corre el modelo: en la tarjeta de este equipo o en la de otro de casa.
    SettingsGroup {
        title: qsTr("Where the model runs")
        SettingRow {
            title: page.remoteMode ? qsTr("On another computer") : qsTr("On this computer")
            descriptionName: "engineWhereNote"
            description: page.remoteMode
                ? qsTr("The model thinks on the graphics card of another computer at home. Tools, conversations and memory stay here.")
                : qsTr("The model runs on the graphics card of this computer.")
            SegmentBar {
                objectName: "engineWhere"
                Segment {
                    objectName: "engineWhereHere"
                    text: qsTr("This computer")
                    checked: !page.remoteMode
                    enabled: page.chat.state !== ChatSession.Generating
                    onClicked: page.settings.setRemoteEngine(false)
                }
                Segment {
                    objectName: "engineWhereRemote"
                    text: qsTr("Another computer")
                    checked: page.remoteMode
                    enabled: page.chat.state !== ChatSession.Generating
                    onClicked: page.settings.setRemoteEngine(true)
                }
            }
        }
    }

    RemoteEngineGroup {
        visible: page.remoteMode
        Layout.fillWidth: true
        settings: page.settings
        chat: page.chat
        link: page.engineLink
        fieldWidth: Math.min(380, page.columnWidth * 0.45)
        nameOf: page.nameOf
    }

    // Sin motor instalado, aquí se instala; las actualizaciones, en Actualizaciones.
    EngineGroup {
        objectName: "engineInstall"
        chat: page.chat
        settings: page.settings
        engineManager: page.engineManager
        visible: !page.remoteMode && (page.engineManager.installedVersion === ""
                 || (page.engineManager.installedRuntime !== "" && !Helpers.samePath(page.engineManager.installedRuntime, page.settings.runtimePath)))
    }

    EngineHero {
        objectName: "engineHero"
        chat: page.chat
        settings: page.settings
        models: page.models
        engineManager: page.engineManager
        modelName: page.loadedModelName
        imageModelName: page.imageModelName
    }

    SettingsGroup {
        visible: !page.remoteMode
        title: qsTr("What is loaded")
        SettingRow {
            title: qsTr("Engine")
            description: qsTr("The helios_runtime program that runs the model.")
            SettingsField {
                id: runtimeField
                objectName: "settingsRuntime"
                placeholderText: qsTr("Path to helios_runtime")
                Layout.preferredWidth: Math.min(380, page.columnWidth * 0.45)
            }
            SettingsButton { text: qsTr("Browse…"); onClicked: runtimeDialog.open() }
        }
        SettingRow {
            id: chatModelRow
            // Lo que se puede elegir: los de texto de la carpeta y, si no está
            // en ella (un fichero de otro sitio), el que hay ahora.
            readonly property var choices: {
                let list = []
                for (const m of page.textModels)
                    list.push({ path: m.path, label: page.installedName(m) })
                const current = modelField.text.trim()
                if (current !== "" && !list.some(c => Helpers.samePath(c.path, current)))
                    list.push({ path: current, label: current.replace(/\\/g, "/").split("/").pop() })
                return list
            }
            readonly property int chosenIndex: choices.findIndex(c => Helpers.samePath(c.path, modelField.text.trim()))
            title: qsTr("Chat model")
            descriptionName: "chatModelNote"
            descriptionColor: page.chatModelError !== "" ? Theme.danger : Theme.textMuted
            description: page.chatModelError !== "" ? page.chatModelError
                : page.textModels.length === 0 && modelField.text === ""
                  ? qsTr("There are no models in the models folder: download one from Models, or choose a file with Browse….")
                  : qsTr("The model you talk to. Changing it reloads it when you save.")
            // La ruta elegida: el desplegable y «Examinar…» la escriben aquí y
            // «Guardar y recargar» la lee.
            SettingsField {
                id: modelField
                objectName: "settingsModel"
                visible: false
                onTextChanged: page.chatModelError = ""
            }
            SettingsCombo {
                id: chatModelBox
                objectName: "settingsChatModel"
                Layout.preferredWidth: Math.min(380, page.columnWidth * 0.45)
                font.pixelSize: Theme.fontSettings
                model: chatModelRow.choices
                textRole: "label"
                valueRole: "path"
                displayText: currentIndex < 0 ? qsTr("Choose a model") : currentText
                chosenIndex: chatModelRow.chosenIndex
                onActivated: index => {
                    modelField.text = chatModelRow.choices[index].path
                    follow()
                }
            }
            SettingsButton { text: qsTr("Browse…"); onClicked: modelDialog.open() }
        }
        SettingRow {
            id: imageModelRow
            // Lo que se puede elegir: ninguno, los de imagen de la carpeta
            // y, si ya no está en ella, el elegido.
            readonly property var choices: {
                let list = [{ path: "", label: qsTr("None") }]
                for (const m of page.imageModels)
                    list.push({ path: m.path, label: page.installedName(m) })
                const current = page.settings.imageModelPath
                if (current !== "" && !list.some(c => Helpers.samePath(c.path, current)))
                    list.push({ path: current, label: current.replace(/\\/g, "/").split("/").pop() })
                return list
            }
            readonly property int chosenIndex: Math.max(0, choices.findIndex(c => c.path === ""
                ? page.settings.imageModelPath === "" : Helpers.samePath(c.path, page.settings.imageModelPath)))
            // El modelo de chat elegido (o el guardado), si el catálogo dice
            // que no conviene para pedirle imágenes.
            readonly property var weakChat: {
                if (page.settings.imageModelPath === "")
                    return null
                const chat = modelField.text.trim() !== "" ? modelField.text.trim() : page.settings.modelPath
                return page.textModels.find(m => m.imageChat === false && Helpers.samePath(m.path, chat)) || null
            }
            title: qsTr("Image model")
            descriptionName: "imageModelNote"
            descriptionColor: weakChat ? Theme.danger : Theme.textMuted
            description: weakChat
                ? qsTr("Images are turned off with %1: it gets the image tool wrong too often. Choose a chat model of 9B or more to create images.").arg(page.installedName(weakChat))
                : page.imageModels.length === 0 && page.settings.imageModelPath === ""
                ? qsTr("There are no image models in the models folder: download one from Models › Image.")
                : qsTr("Creates the images you ask for in the chat. It is kept apart: changing it does not reload the chat model.")
            SettingsCombo {
                id: imageModelBox
                objectName: "settingsImageModel"
                Layout.preferredWidth: Math.min(380, page.columnWidth * 0.45)
                font.pixelSize: Theme.fontSettings
                model: imageModelRow.choices
                textRole: "label"
                valueRole: "path"
                chosenIndex: imageModelRow.chosenIndex
                onActivated: index => {
                    page.settings.imageModelPath = imageModelRow.choices[index].path
                    // Al elegir, el ComboBox suelta el enlace: se vuelve a atar
                    // para que siga a lo elegido en Modelos.
                    follow()
                }
            }
        }
        SettingRow {
            title: qsTr("Context")
            description: !page.draftAuto ? qsTr("How many tokens of conversation the model keeps in mind.")
                : page.settings.contextTokens === 0 && page.chat.contextLength > 0
                  ? qsTr("%1 tokens with this model").arg(page.chat.contextLength)
                  : qsTr("The engine chooses it from the free memory.")
            SettingsSpin {
                id: contextBox
                objectName: "settingsContext"
                visible: !page.draftAuto
                editable: true
                from: 1024
                to: 1048576
                stepSize: 1024
            }
            SegmentBar {
                Segment {
                    objectName: "settingsContextAuto"
                    text: qsTr("Automatic")
                    checked: page.draftAuto
                    onClicked: page.draftAuto = true
                }
                Segment {
                    objectName: "settingsContextFixed"
                    text: qsTr("Fixed")
                    checked: !page.draftAuto
                    onClicked: page.draftAuto = false
                }
            }
        }
    }
    // Motor, modelo y contexto se aplican juntos: con algo cambiado sale esta
    // barra, con lo que falta y el botón que lo guarda y recarga el modelo.
    Rectangle {
        objectName: "saveBar"
        visible: !page.remoteMode && (page.engineUnsaved || page.chatModelError !== "")
        Layout.fillWidth: true
        Layout.topMargin: 4
        implicitHeight: saveRow.implicitHeight + 24
        radius: 14
        color: Theme.surface
        border.width: 1
        border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
        RowLayout {
            id: saveRow
            x: 20
            width: parent.width - 34
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Label {
                objectName: "settingsUnsaved"
                Layout.fillWidth: true
                text: page.engineUnsaved
                    ? qsTr("Not saved yet: press Save and reload to apply these changes. If you leave, they are lost.")
                    : qsTr("Engine, model and context change together, reloading the model. The conversation on screen is kept.")
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSettings
                color: Theme.textSoft
            }
            SettingsButton {
                objectName: "settingsDiscard"
                kind: "quiet"
                text: qsTr("Discard")
                onClicked: page.load()
            }
            SettingsButton {
                objectName: "settingsSave"
                kind: "accent"
                text: qsTr("Save and reload")
                // A media respuesta no se cambia de modelo.
                enabled: page.chat.state !== ChatSession.Generating
                onClicked: {
                    // Un modelo de imagen no se carga para conversar.
                    if (page.models.kindOf(modelField.text) === "video") {
                        page.chatModelError = qsTr("That is a video model: it cannot be loaded to chat. Use it in the Studio.")
                        return
                    }
                    if (page.models.kindOf(modelField.text) === "image") {
                        page.chatModelError = qsTr("That is an image model: it cannot be loaded to chat. Choose it as the image model.")
                        return
                    }
                    page.settings.setEngine(runtimeField.text, modelField.text,
                                            page.draftAuto ? 0 : contextBox.value)
                }
            }
        }
    }
    // Los modelos bajados: aquí se elige cuál se usa para texto y cuál
    // para imagen. Bajarlos es cosa de Modelos (el catálogo).
    SettingsGroup {
        visible: !page.remoteMode
        title: qsTr("Models on this computer")
        actions: SegmentBar {
            Segment {
                objectName: "installedText"
                text: qsTr("Text")
                hint: qsTr("Models to chat with")
                checked: page.installedKind === "text"
                onClicked: page.installedKind = "text"
            }
            Segment {
                objectName: "installedImage"
                text: qsTr("Image")
                hint: qsTr("Models that create images")
                checked: page.installedKind === "image"
                onClicked: page.installedKind = "image"
            }
            Segment {
                objectName: "installedVideo"
                text: qsTr("Video")
                hint: qsTr("Models that create videos")
                checked: page.installedKind === "video"
                onClicked: page.installedKind = "video"
            }
        }
        SettingRow {
            title: qsTr("Folder")
            SettingsButton {
                text: qsTr("Change…")
                onClicked: modelsFolderDialog.open()
            }
            below: CopyablePath {
                objectName: "modelsFolder"
                Layout.fillWidth: true
                text: page.models.folder === "" ? qsTr("None: nothing is being saved to disk.") : page.settings.modelsFolder
            }
        }
        SettingRow {
            visible: page.libraryInstalled.length === 0
            descriptionName: "installedEmpty"
            description: page.installedKind === "image"
                ? qsTr("There are no image models in this folder yet. Download one in Models › Image.")
                : page.installedKind === "video"
                ? qsTr("There are no video models in this folder yet. Download one in Models › Video.")
                : qsTr("There are no models in this folder yet. Download one in Models.")
            SettingsButton {
                objectName: "openCatalog"
                text: qsTr("Open the catalog")
                onClicked: {
                    page.catalogRequested(page.installedKind)
                }
            }
        }
        Repeater {
            model: page.libraryInstalled
            // Como en el catálogo: el icono, el nombre y una línea con el
            // fichero y lo que ocupa; el que está en uso, resaltado.
            Item {
                id: installedRow
                required property var modelData
                readonly property bool inUse: Helpers.samePath(modelData.path, page.chosenOf(modelData.kind))
                // Para las pruebas, como en las demás filas.
                readonly property string title: page.installedName(modelData)
                readonly property string description: modelData.file + " · " + Helpers.gigabytes(modelData.size)
                                                      + (inUse ? " · " + qsTr("in use") : "")
                objectName: "installedModel"
                width: parent ? parent.width : 0
                implicitHeight: installedHead.implicitHeight + 32

                Rectangle {
                    visible: !installedRow.Positioner.isFirstItem
                    x: 20
                    width: parent.width - 40
                    height: 1
                    color: Theme.hairline
                }
                Rectangle {
                    x: 6
                    y: 6
                    width: parent.width - 12
                    height: parent.height - 12
                    radius: 8
                    color: Theme.surface
                    opacity: installedRow.inUse ? 1 : installedHover.hovered ? 0.7 : 0
                }
                HoverHandler { id: installedHover }
                RowLayout {
                    id: installedHead
                    x: 20
                    width: parent.width - 40
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 14
                    ModelTile {
                        name: installedRow.title
                        kind: installedRow.modelData.kind
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: installedRow.title
                            elide: Text.ElideRight
                            font.pixelSize: Theme.fontSize + 1
                            font.weight: Font.Medium
                            color: Theme.text
                        }
                        Label {
                            Layout.fillWidth: true
                            text: installedRow.modelData.file + " · " + Helpers.gigabytes(installedRow.modelData.size)
                            elide: Text.ElideMiddle
                            font.pixelSize: Theme.fontSettings
                            color: Theme.textMuted
                        }
                    }
                    // En uso: se dice en el color de acento, no con un botón apagado.
                    Label {
                        visible: installedRow.inUse
                        text: qsTr("In use")
                        font.pixelSize: Theme.fontSettings
                        color: Theme.accent
                    }
                    SettingsButton {
                        objectName: "useModel"
                        visible: !installedRow.inUse
                        kind: "accent"
                        text: installedRow.inUse ? qsTr("In use") : qsTr("Use")
                        enabled: !installedRow.inUse && (!Helpers.converses(installedRow.modelData.kind)
                                                         || page.chat.state !== ChatSession.Generating)
                        onClicked: page.useModel(installedRow.modelData.path)
                    }
                    SettingsButton {
                        objectName: "deleteModel"
                        text: qsTr("Delete…")
                        enabled: !installedRow.inUse
                        onClicked: {
                            confirmModelDelete.file = installedRow.modelData.file
                            confirmModelDelete.open()
                        }
                    }
                }
            }
        }
    }
    SettingsNote {
        visible: page.modelsNote !== ""
        Layout.fillWidth: true
        color: Theme.danger
        text: page.modelsNote
    }

    // Soltar el modelo sin uso: se aplica al momento, sin recargar.
    SettingsGroup {
        title: qsTr("Graphics card memory")
        SettingRow {
            title: qsTr("Release the model when unused")
            description: page.settings.unloadMinutes === 0
                ? qsTr("The model stays loaded while Hex-core is open.")
                : qsTr("After this long without use the engine closes and frees the VRAM and RAM. Your next message loads it again; the conversation is kept.")
            SegmentBar {
                Repeater {
                    model: [5, 10, 30, 60, 0]
                    Segment {
                        required property int modelData
                        objectName: "unloadAfter" + modelData
                        text: modelData === 0 ? qsTr("Never")
                            : modelData === 60 ? qsTr("1 h")
                            : qsTr("%1 min").arg(modelData)
                        checked: page.settings.unloadMinutes === modelData
                        onClicked: page.settings.unloadMinutes = modelData
                    }
                }
            }
        }
        // Experimental: el motor decide al cargar; cambiarlo recarga el modelo.
        SettingRow {
            title: qsTr("Compute on the CPU the experts that don't fit on the card (experimental)")
            description: qsTr("For models with experts. When they don't all fit in the graphics card memory, the engine decides on loading whether computing them on the processor is faster than bringing them to the card. Changing it reloads the model.")
            HxSwitch {
                objectName: "settingsExpertsOnCpu"
                text: qsTr("Compute on the CPU the experts that don't fit on the card (experimental)")
                on: page.settings.expertsOnCpu
                onClicked: page.settings.expertsOnCpu = !page.settings.expertsOnCpu
            }
        }
    }
}
