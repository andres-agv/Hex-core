import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// La ventana: una barra lateral y, a su derecha, la conversación o los ajustes.
// Con los ajustes abiertos la barra lateral pasa a ser su menú de secciones.
//
// Cada parte va en su fichero (`Sidebar`, `ConversationView`, `SettingsView`…)
// y recibe lo que usa como propiedades; lo que cambia la ventana (qué se
// enseña, los adjuntos) se pide con señales. Aquí queda el estado de la
// ventana y cómo se unen las partes.
ApplicationWindow {
    id: window

    required property ChatSession chat
    required property AppSettings settings
    // El catálogo de modelos y lo que hay en la carpeta de modelos.
    required property ModelLibrary models
    // El nombre del modelo cargado: el del catálogo con su variante o, si no
    // está en el catálogo, el del fichero. La arquitectura del motor no vale:
    // los Qwen 3.5 dicen «qwen2».
    readonly property string loadedModelName: modelName(chat.modelPath)
    function modelName(path) {
        const file = String(path).replace(/\\/g, "/").split("/").pop()
        if (file === "")
            return chat.architecture
        // Solo el nombre del catálogo: la variante («Para 8 GB») se elige en
        // Modelos y aquí no dice nada útil.
        for (const m of models.catalog)
            for (const v of m.variants)
                if (v.file.toLowerCase() === file.toLowerCase())
                    return m.name
        return file.replace(/\.hnf$/i, "")
    }
    // Los modelos de texto de la carpeta, con su nombre, para cambiar de
    // modelo desde la píldora de la cabecera.
    // Con el motor de otro equipo, los de aquel (por el nombre del fichero).
    readonly property var textModelChoices: settings.remoteEngine
        ? (engineLink ? engineLink.models.filter(m => Helpers.converses(m.kind)).map(m => ({ path: m.file, label: modelName(m.file) })) : [])
        : models.installed.filter(m => Helpers.converses(m.kind)).map(m => ({ path: m.path, label: modelName(m.path) }))
    readonly property var imageModelChoices: settings.remoteEngine
        ? (engineLink ? engineLink.models.filter(m => m.kind === "image").map(m => ({ path: m.file, label: modelName(m.file) })) : [])
        : models.installed.filter(m => m.kind === "image").map(m => ({ path: m.path, label: modelName(m.path) }))
    required property EngineManager engines
    required property AppUpdater updater
    // La memoria entre conversaciones; null si no se pudo abrir memory.db.
    property MemoryService memory: null
    // El acceso desde el móvil; null si no lo hay (pruebas).
    property RemoteServer remote: null
    // El motor entre equipos: el de este prestado y el de otro usado aquí.
    property EngineServer lender: null
    property EngineLink engineLink: null
    // Generar imágenes y videos fuera del chat.
    required property Studio studioService
    // Lo que el agente dejó vigilando y los comandos que siguen en marcha.
    required property Watchers watchers
    // Por qué no se guardan las conversaciones, si no se pudo abrir el fichero.
    required property string storageError
    // Las imágenes que acompañarán al mensaje siguiente (URL), en su orden.
    property var attachedImages: []
    property var attachedDocuments: []
    // Lo que se adjunta como imagen; cualquier otro fichero va como documento.
    readonly property var imageSuffixes: ["png", "jpg", "jpeg", "bmp", "gif", "webp"]
    // Se enseñan los ajustes en vez de la conversación, y qué sección.
    property bool showSettings: false
    // La barra lateral se puede plegar para dejar todo el ancho a la conversación.
    property bool sidebarOpen: true
    property int settingsSection: 0
    // El cartel de versión nueva se ha cerrado: no vuelve hasta el próximo arranque.
    property bool updateBannerClosed: false

    // Las secciones de los ajustes, en el orden en que salen en el menú y
    // agrupadas. `page` es su página en SettingsView (y lo que guarda
    // `settingsSection`). Las que aún no existen se enseñan apagadas, para que
    // se vea adónde irán.
    readonly property var sections: [
        { group: qsTr("Model"), name: qsTr("Engine and model"), about: qsTr("What is loaded, how much context it has and when it is released to free the graphics card."), icon: "cpu", page: 0, ready: true },
        { group: qsTr("Model"), name: qsTr("Models"), about: qsTr("Hex's catalog. Models are downloaded only when you ask; once downloaded, choose them in Engine and model. Without Internet, the ones you have keep working."), icon: "boxes", page: 1, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Conversation"), about: qsTr("How the model answers: how freely it chooses its words."), icon: "message-square", page: 2, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Personality"), about: qsTr("Who the assistant is: its name, what it calls you, its tone and your standing instructions. From the next conversation."), icon: "user", page: 9, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Memory"), about: qsTr("What Hex remembers between conversations. You can see, change and forget all of it."), icon: "bookmark", page: 10, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Web"), about: qsTr("Whether the model may search the web and read pages, and which search engine it uses."), icon: "globe", page: 3, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Tools"), icon: "wrench", page: 7, ready: false },
        { group: qsTr("Application"), name: qsTr("Interface"), about: qsTr("How Hex looks and starts: the colours, the accent, the language, and whether it stays on in the background. Everything applies at once."), icon: "palette", page: 4, ready: true },
        { group: qsTr("Application"), name: qsTr("Data"), about: qsTr("Where your conversations, models and settings are kept on this computer."), icon: "database", page: 5, ready: true },
        { group: qsTr("Application"), name: qsTr("Updates"), about: qsTr("New versions of Hex and of the Héctor engine. Nothing is installed without asking you."), icon: "refresh-cw", page: 6, ready: true },
        { group: qsTr("Devices"), name: qsTr("External access"), about: qsTr("Use Hex from your phone. Nothing is reachable from outside until you turn it on."), icon: "smartphone", page: 8, ready: true }
    ]
    readonly property var settingsEntry: sections.find(s => s.page === settingsSection)
    readonly property string settingsTitle: settingsEntry ? settingsEntry.name : ""
    readonly property string settingsAbout: settingsEntry && settingsEntry.about ? settingsEntry.about : ""

    width: 1040
    height: 680
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    title: "Hex-core " + Qt.application.version
    // Sin la franja del título: lo de Hex sube hasta arriba y del sistema
    // quedan la sombra y los bordes. En Windows la quita `TitleBar.hideCaption`
    // (al arrancar) en una ventana normal; los tres botones son `WindowButtons`
    // (los de Windows no siguen el tema).
    // En Linux no hay cómo quitar solo la franja: la ventana va sin marco, y
    // el suyo (la raya y los bordes de los que se tira) es `WindowEdges`.
    readonly property bool frameless: Qt.platform.os === "linux"
    readonly property bool ownBar: frameless || Qt.platform.os === "windows"
    flags: frameless ? Qt.Window | Qt.FramelessWindowHint : Qt.Window
    // La ventana no aparta lo suyo de esa franja: la ocupa `TitleStrip`.
    topPadding: 0
    // Lo que ocupan arriba a la derecha los botones de la ventana.
    readonly property real frameButtons: frameControls.visible ? frameControls.width : 0
    // El panel lateral está a la vista (puede estarlo sin nada abierto).
    property bool sidePanelOpen: false
    // Cuántos ficheros tenía la mesa la última vez que cambió.
    property int deskCount: 0
    // La letra de la aplicación (ver `applyStyle`): los controles heredan la de
    // la ventana, que por defecto es la del tema del sistema y no esa.
    font.family: Qt.application.font.family
    font.hintingPreference: Font.PreferNoHinting
    // El fondo es el de la barra lateral; la conversación y los ajustes van
    // encima, en un panel redondeado (`panel`).
    // Sin marco, las esquinas redondas las pone Hex: la ventana es
    // transparente y el fondo, un rectángulo redondeado (`frameBackdrop`).
    // Hace falta un escritorio que componga; sin él salen negras.
    readonly property real cornerRadius: frameless && visibility === Window.Windowed ? 10 : 0
    color: frameless ? "transparent" : Theme.sidebar
    Rectangle {
        id: frameBackdrop
        objectName: "frameBackdrop"
        visible: window.frameless
        anchors.fill: parent
        z: -1
        radius: window.cornerRadius
        color: Theme.sidebar
    }
    // La barra de título de Windows, con los colores del tema y no con el acento del sistema.
    readonly property var frameColors: [Theme.sidebar, Theme.textSoft, Theme.light]
    function paintFrame() {
        TitleBar.paint(window, Theme.sidebar, Theme.textSoft, !Theme.light)
    }
    WindowButtons {
        id: frameControls
        visible: window.ownBar
        target: window
        cornerRadius: window.cornerRadius
        anchors.top: parent.top
        anchors.right: parent.right
        z: 5
    }
    WindowEdges {
        objectName: "windowEdges"
        enabled: window.frameless
        visible: window.frameless && window.visibility === Window.Windowed
        target: window
        cornerRadius: window.cornerRadius
        anchors.fill: parent
        z: 20
    }
    onFrameColorsChanged: paintFrame()
    Component.onCompleted: {
        paintFrame()
        if (ownBar && !frameless)
            TitleBar.hideCaption(window)
        // La bienvenida sale sola una vez: sin motor ni modelo y sin haberse hecho.
        if (!settings.setupDone && !settings.configured && !settings.remoteEngine)
            welcome.open(false)
    }

    // Lo que no se dibuja a mano (diálogos, barras de desplazamiento, cajas de
    // número) toma de aquí los colores del tema.
    // El tema elegido en los ajustes.
    Binding {
        target: Theme
        property: "name"
        value: settings.theme
    }
    Binding {
        target: Theme
        property: "accentName"
        value: settings.accent
    }

    palette.window: Theme.window
    palette.windowText: Theme.text
    palette.base: Theme.surface
    palette.alternateBase: Theme.surfaceHover
    palette.text: Theme.text
    palette.button: Theme.surface
    palette.buttonText: Theme.text
    palette.brightText: Theme.text
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentText
    palette.placeholderText: Theme.textDim
    palette.toolTipBase: Theme.surfaceHover
    palette.toolTipText: Theme.text
    palette.light: Theme.surfaceHover
    palette.midlight: Theme.surfaceHover
    palette.mid: Theme.hairline
    palette.dark: Theme.sidebar
    palette.shadow: "#000000"

    // Hay un motor más nuevo que el instalado (sin motor instalado no es una
    // actualización: se instala en Motor y modelo).
    readonly property bool engineUpdate: engines.updateAvailable && engines.installedVersion !== ""

    // Sin motor o sin modelo, lo que se está bajando para tenerlos (lo pidió la
    // bienvenida o Ajustes), para decirlo en vez de «no hay motor ni modelo».
    readonly property string pendingSetup: {
        if (settings.configured || settings.remoteEngine)
            return ""
        if (settings.runtimePath === "" && (engines.state === "downloading" || engines.state === "verifying"))
            return qsTr("Downloading the Héctor engine… %1 %").arg(Math.floor(100 * engines.received / Math.max(1, engines.total)))
        if (settings.modelPath !== "")
            return ""
        let stopped = ""
        for (const m of models.catalog) {
            if (!Helpers.converses(m.kind))
                continue
            for (const v of m.variants) {
                if (v.state === "downloading" || v.state === "verifying")
                    return qsTr("Downloading %1… %2 %").arg(m.name).arg(Math.floor(100 * Helpers.received(models.progress, v) / Math.max(1, v.size)))
                // Parada o fallida: se dice por qué y dónde se sigue.
                if (stopped === "" && v.state === "failed" && v.error)
                    stopped = qsTr("%1 could not be downloaded: %2").arg(m.name).arg(v.error)
                else if (stopped === "" && v.state === "paused")
                    stopped = qsTr("%1 is paused at %2 %. It continues in Settings › Models.")
                        .arg(m.name).arg(Math.floor(100 * v.received / Math.max(1, v.size)))
            }
        }
        return stopped
    }

    // Ir a Ajustes › Actualizaciones.
    function openUpdates() {
        settingsSection = 6
        showSettings = true
    }

    // La lista se sustituye entera: es lo que avisa a quien la enseña.
    // Las imágenes van aparte, y solo si el modelo ve; lo demás son documentos.
    function attach(urls) {
        const images = []
        for (let i = 0; i < attachedImages.length; ++i)
            images.push(attachedImages[i])
        const documents = []
        for (let i = 0; i < attachedDocuments.length; ++i)
            documents.push(attachedDocuments[i])
        for (let i = 0; i < urls.length; ++i) {
            const url = urls[i].toString()
            const image = imageSuffixes.indexOf(url.split(".").pop().toLowerCase()) >= 0
            if (image && !chat.vision)
                continue
            const list = image ? images : documents
            if (list.indexOf(url) < 0)
                list.push(url)
        }
        attachedImages = images
        attachedDocuments = documents
    }

    function detachDocument(index) {
        const documents = []
        for (let i = 0; i < attachedDocuments.length; ++i)
            if (i !== index)
                documents.push(attachedDocuments[i])
        attachedDocuments = documents
    }

    function detach(index) {
        const images = []
        for (let i = 0; i < attachedImages.length; ++i)
            if (i !== index)
                images.push(attachedImages[i])
        attachedImages = images
    }

    // Con un mensaje a medias, el agente no cambia de conversación por su cuenta.
    readonly property bool drafting: conversationView.drafting
    // Se pulsó un aviso (`Background`): a donde pasó lo que decía.
    function openNotice(kind, conversation) {
        showSettings = false
        studioState.open = kind === "studio"
        if (conversation > 0 && conversation !== chat.currentConversation)
            chat.openConversation(conversation)
    }
    // La dirección `file:` de una ruta del equipo.
    function localFile(path) {
        return Helpers.localFile(path)
    }

    // Guarda y abre lo que sale en los mensajes; una para toda la ventana.
    FileActions {
        id: fileActions
        chat: window.chat
        tabs: panelTabs
    }
    // El Estudio en esta ventana: si se ve, qué se mira y con qué modelo.
    StudioState {
        id: studioState
        objectName: "studioState"
        service: window.studioService
        chat: window.chat
        settings: window.settings
        models: window.models
        engineLink: window.engineLink
        nameOf: window.modelName
        onCatalogRequested: kind => {
            settingsView.openCatalog(kind)
            window.showSettings = true
        }
    }
    // Lo abierto al lado de la conversación (lo pinta `SidePanel`).
    PanelTabs {
        id: panelTabs
        objectName: "openTabs"
        onShown: {
            window.showSettings = false
            studioState.open = false
            window.sidePanelOpen = true
        }
        // Cerrar lo último cierra el panel.
        onCountChanged: if (count === 0) window.sidePanelOpen = false
    }
    // Un fichero de la mesa cambió (lo cambió el modelo, o se deshizo): si está
    // abierto, se ve ya como queda. La mesa es del chat: en el agente no está.
    Connections {
        target: window.chat.desk
        function onFileChanged(path) {
            panelTabs.refreshFile(path)
        }
        // El modelo puso los primeros ficheros: se enseña. (Al abrir una
        // conversación que ya la tiene no hay respuesta en curso.)
        function onCountChanged() {
            const count = window.chat.desk.count
            if (count > 0 && window.deskCount === 0 && window.chat.state === ChatSession.Generating)
                panelTabs.openDesk()
            window.deskCount = count
        }
    }
    Connections {
        target: window.chat
        function onModeChanged() {
            if (window.chat.mode !== "chat")
                panelTabs.closeDesk()
        }
    }
    // El modelo quiere enseñar algo: un fichero, una página, o un documento que
    // acaba de crear.
    Connections {
        target: window.chat
        function onShowRequested(what) {
            if (what.path)
                panelTabs.openFile(what.path)
            else if (what.page)
                panelTabs.openPage(what.page)
            else if (what.document) {
                // Solo lo que se ve aquí: un Word no abre su programa sin pedirlo.
                const path = window.chat.previewDocument(what.document)
                if (path !== "" && FilePreview.kind(path) !== "none")
                    panelTabs.openFile(path)
            }
        }
    }

    // Lo alto de la ventana que no ocupa un botón sirve para moverla, y con
    // dos pulsaciones, para maximizarla. Va debajo de todo lo demás.
    Item {
        objectName: "dragBar"
        anchors.left: parent.left
        anchors.right: parent.right
        height: Theme.barHeight
        DragHandler {
            target: null
            onActiveChanged: if (active) window.startSystemMove()
        }
        TapHandler {
            onDoubleTapped: window.visibility === Window.Maximized ? window.showNormal() : window.showMaximized()
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- Barra lateral ----
        // Se pliega deslizándose: el hueco se estrecha y ella, con su ancho de
        // siempre, sale por la izquierda (así su contenido no se recoloca).
        Item {
            id: sidebarSlot
            // Con los ajustes abiertos es su menú: entonces siempre está.
            readonly property bool shown: window.sidebarOpen || window.showSettings
            property real reveal: shown ? 1 : 0
            Behavior on reveal {
                NumberAnimation { duration: Theme.slideMs; easing.type: Easing.OutCubic }
            }
            visible: shown || reveal > 0
            clip: true
            Layout.preferredWidth: Theme.sidebarWidth * reveal
            Layout.fillHeight: true
        Sidebar {
            width: Theme.sidebarWidth
            height: parent.height
            anchors.right: parent.right
            chat: window.chat
            updater: window.updater
            engines: window.engines
            settings: window.settings
            studio: studioState
            watchers: window.watchers
            loadedModelName: window.loadedModelName
            pendingSetup: window.pendingSetup
            engineUpdate: window.engineUpdate
            showSettings: window.showSettings
            sections: window.sections
            settingsSection: window.settingsSection
            onHideRequested: window.sidebarOpen = false
            onSettingsRequested: window.showSettings = true
            onUpdatesRequested: window.openUpdates()
            onConversationRequested: window.showSettings = false
            onSectionChosen: page => window.settingsSection = page
            onLogRequested: path => {
                panelTabs.openFile(path)
                window.sidePanelOpen = true
            }
            onEngineRequested: {
                window.settingsSection = 0
                window.showSettings = true
            }
        }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
        // ---- La barra de arriba ----
        TitleStrip {
            Layout.fillWidth: true
            chat: window.chat
            settings: window.settings
            studio: studioState
            pendingSetup: window.pendingSetup
            loadedModelName: window.loadedModelName
            imageModelName: window.modelName(window.settings.activeImageModel)
            textModels: window.textModelChoices
            imageModels: window.imageModelChoices
            showSettings: window.showSettings
            sidebarOpen: window.sidebarOpen
            sidePanelOpen: window.sidePanelOpen
            buttonsRoom: window.frameButtons
            onSidebarRequested: window.sidebarOpen = true
            onSidePanelToggled: window.sidePanelOpen = !window.sidePanelOpen
            onModelsWanted: {
                if (window.settings.remoteEngine && window.settings.remotePaired && window.engineLink
                        && window.engineLink.modelsState !== "loading")
                    window.engineLink.refreshModels()
            }
            onEngineSettingsRequested: {
                window.settingsSection = 0
                window.showSettings = true
            }
        }
        // ---- El panel: la conversación o los ajustes, separado del borde
        // de la ventana y de la barra lateral ----
        Rectangle {
            id: panel
            objectName: "panel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.bottomMargin: Theme.panelGap
            Layout.rightMargin: Theme.panelGap
            Layout.leftMargin: Theme.panelGap * (1 - sidebarSlot.reveal)
            radius: Theme.panelRadius
            color: Theme.window
            border.width: 1
            border.color: Theme.panelEdge
            Item {
                anchors.fill: parent
                anchors.margins: 1
                RowLayout {
                    anchors.fill: parent
                    spacing: 0
                    // ---- Ajustes ----
                    ColumnLayout {
                        visible: window.showSettings
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 0
                        UpdateBanner {
                            updater: window.updater
                            engines: window.engines
                            engineUpdate: window.engineUpdate
                            closed: window.updateBannerClosed
                            onUpdatesPage: window.showSettings && window.settingsSection === 6
                            onShowRequested: window.openUpdates()
                            onCloseRequested: window.updateBannerClosed = true
                        }
                        SettingsView {
                            id: settingsView
                            objectName: "settingsView"
                            visible: window.showSettings
                            chat: window.chat
                            settings: window.settings
                            models: window.models
                            loadedModelName: window.loadedModelName
                            imageModelName: window.modelName(window.settings.activeImageModel)
                            engineManager: window.engines
                            updater: window.updater
                            memory: window.memory
                            remote: window.remote
                            lender: window.lender
                            engineLink: window.engineLink
                            nameOf: window.modelName
                            section: window.settingsSection
                            onSectionRequested: page => window.settingsSection = page
                            onWelcomeRequested: welcome.open(true)
                            title: window.settingsTitle
                            about: window.settingsAbout
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                        }
                    }

                    // ---- Conversación ----
                    ColumnLayout {
                        visible: !window.showSettings
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 0
                        // El Estudio va en el sitio de la conversación.
                        UpdateBanner {
                            updater: window.updater
                            engines: window.engines
                            engineUpdate: window.engineUpdate
                            closed: window.updateBannerClosed
                            onUpdatesPage: window.showSettings && window.settingsSection === 6
                            onShowRequested: window.openUpdates()
                            onCloseRequested: window.updateBannerClosed = true
                        }
                        StudioView {
                            visible: studioState.open
                            studio: studioState
                            fileActions: fileActions
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                        }
                        ConversationView {
                            id: conversationView
                            visible: !studioState.open
                            onStudioRequested: studioState.open = true
                            chat: window.chat
                            settings: window.settings
                            fileActions: fileActions
                            storageError: window.storageError
                            attachedImages: window.attachedImages
                            attachedDocuments: window.attachedDocuments
                            onAttachRequested: urls => window.attach(urls)
                            onImageRemoved: index => window.detach(index)
                            onDocumentRemoved: index => window.detachDocument(index)
                            onSent: {
                                window.attachedImages = []
                                window.attachedDocuments = []
                            }
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                        }
                    }

                    // ---- El panel lateral: lo que se abre al lado, y la raya
                    // con la que se le cambia el ancho ----
                    Rectangle {
                        id: sideEdge
                        visible: sideSlot.visible
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                        color: Theme.hairline
                        MouseArea {
                            objectName: "sidePanelEdge"
                            anchors.fill: parent
                            anchors.leftMargin: -4
                            anchors.rightMargin: -4
                            cursorShape: Qt.SplitHCursor
                            preventStealing: true
                            property real startX: 0
                            property real startWidth: 0
                            onPressed: mouse => {
                                startX = mapToItem(null, mouse.x, 0).x
                                startWidth = sidePanel.width
                            }
                            onPositionChanged: mouse => {
                                if (pressed)
                                    sidePanel.wanted = startWidth + startX - mapToItem(null, mouse.x, 0).x
                            }
                            onReleased: window.settings.sidePanelWidth = Math.round(sidePanel.width)
                        }
                    }
                    // Se abre deslizándose desde la derecha: el hueco crece y
                    // el panel, con su ancho final, no cambia de tamaño (una
                    // página no se recoloca a cada paso). Con los ajustes se
                    // quita y vuelve de golpe.
                    Item {
                        id: sideSlot
                        property real reveal: window.sidePanelOpen ? 1 : 0
                        Behavior on reveal {
                            NumberAnimation { duration: Theme.slideMs; easing.type: Easing.OutCubic }
                        }
                        visible: (window.sidePanelOpen || reveal > 0) && !window.showSettings && !studioState.open
                        clip: true
                        Layout.fillHeight: true
                        Layout.preferredWidth: sidePanel.width * reveal
                        SidePanel {
                            id: sidePanel
                            tabs: panelTabs
                            fileActions: fileActions
                            // Lo que se pide, y lo que cabe dejando sitio a la conversación.
                            property real wanted: window.settings.sidePanelWidth
                            readonly property real most: Math.max(300, sideSlot.parent.width - 400)
                            network: window.settings.webAllowed
                            height: parent.height
                            width: Math.max(300, Math.min(wanted, most))
                        }
                    }
                }
            }
        }
        }
    }

    // Lo que se quedó bajando al cerrar Hex (motor o primer modelo), se retoma al abrirlo.
    SetupResume {
        settings: window.settings
        models: window.models
        engines: window.engines
        active: window.settings.setupDone && !welcome.visible
    }

    // La bienvenida, encima de todo (la intro y los pasos del primer arranque).
    Welcome {
        id: welcome
        objectName: "welcome"
        anchors.fill: parent
        z: 10
        radius: window.cornerRadius
        settings: window.settings
        models: window.models
        engines: window.engines
    }
}
