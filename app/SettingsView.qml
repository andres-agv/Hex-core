import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// Los ajustes, a ventana completa: el menú de secciones va en la barra lateral
// (Main.qml) y aquí se enseña la sección elegida, con su nombre arriba.
//
// Cada sección son grupos: un título y una tarjeta con filas, cada fila con su
// nombre y lo que hace a la izquierda y el control a la derecha (`Group` y
// `SettingRow`). Lo que no cabe al lado (miniaturas, progreso, avisos) va
// debajo de la fila (`below`).
//
// Motor, modelo y contexto se editan en borrador y se aplican juntos con su
// botón, porque recargan el modelo. Lo demás se aplica según se cambia.
Item {
    id: view

    required property ChatSession chat
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engineManager
    required property AppUpdater updater
    // La memoria entre conversaciones; null si no se pudo abrir memory.db.
    property MemoryService memory: null
    // El nombre del modelo cargado, como lo enseña la cabecera del chat.
    property string loadedModelName: ""
    // Qué sección se enseña: su página (`page` en `sections` de Main.qml).
    property int section: 0
    // Pide enseñar otra sección (la cambia Main.qml).
    signal sectionRequested(int page)
    // Su nombre, para la cabecera.
    property string title: ""
    readonly property int fontSize: Theme.fontSize
    readonly property int fontSmall: Theme.fontSmall + 1
    // La columna de las tarjetas: todo el ancho que haya, hasta 960.
    readonly property int columnWidth: Math.min(width - 64, 960)

    property bool draftAuto: true
    property bool loading: false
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

    function load() {
        loading = true
        chatModelError = ""
        runtimeField.text = settings.runtimePath
        modelField.text = settings.modelPath
        // Las rutas largas se ven por su principio.
        runtimeField.cursorPosition = 0
        modelField.cursorPosition = 0
        draftAuto = settings.contextTokens === 0
        contextBox.value = settings.contextTokens > 0 ? settings.contextTokens : 8192
        temperatureField.text = settings.temperature < 0 ? "0.7" : String(settings.temperature)
        loading = false
    }

    // La temperatura escrita, o -1 si no es un número de 0 a 2.
    function typedTemperature() {
        const text = temperatureField.text.trim().replace(",", ".")
        const value = Number(text)
        return text !== "" && isFinite(value) && value >= 0 && value <= 2 ? value : -1
    }

    // Los buscadores, en el orden en que se enseñan.
    readonly property var engines: [
        { id: "duckduckgo", name: "DuckDuckGo", site: "", placeholder: "",
          about: qsTr("Free and without a key. Sometimes it answers with an anti-robot check, and then searches fail for a while.") },
        { id: "tavily", name: "Tavily", site: "https://app.tavily.com", placeholder: "tvly-…",
          about: qsTr("A search service made for AI models. Its free plan gives 1,000 searches a month, without a card.") },
        { id: "brave", name: "Brave", site: "https://api-dashboard.search.brave.com", placeholder: "BSA…",
          about: qsTr("Brave's own index of the web, through its Search API. It has a free plan with a monthly limit; the key is in its dashboard.") },
        { id: "searxng", name: "SearXNG", site: "", placeholder: "https://searx.example.org",
          about: qsTr("A metasearch engine you run yourself, or one you trust. Give the address of the server; it must have the JSON format enabled (formats: json, under search, in its settings.yml).") }
    ]
    readonly property var engine: engines.find(e => e.id === settings.searchEngine) || engines[0]
    // Lo guardado del buscador elegido. `credentialTick` cambia con cada cambio
    // de los ajustes de búsqueda, para que se vuelva a leer.
    property int searchRevision: 0
    readonly property string credentialTick: searchRevision < 0 ? "x" : ""
    readonly property bool saved: searchRevision >= 0 && settings.searchEngine !== "duckduckgo"
                                  && settings.hasSearchCredential(settings.searchEngine)
    property string searchNote: ""
    property bool searchNoteBad: false
    property string testing: ""

    function engineName(id) {
        const found = engines.find(e => e.id === id)
        return found ? found.name : id
    }

    function saveCredential() {
        const error = settings.setSearchCredential(settings.searchEngine, credentialField.text)
        searchNote = error
        searchNoteBad = error !== ""
        if (error === "")
            credentialField.text = ""
    }

    Connections {
        target: view.settings
        function onSearchChanged() {
            view.searchRevision++
        }
        function onSearchTested(engine, results, error) {
            view.testing = ""
            if (engine !== view.settings.searchEngine)
                return
            view.searchNoteBad = error !== ""
            view.searchNote = error !== "" ? error : qsTr("It works: the test search gave %1 results.").arg(results)
        }
    }

    onVisibleChanged: if (visible) { load(); lookAtModels(); lookAtEngine() }
    onSectionChanged: { lookAtModels(); lookAtEngine() }

    // ---- Motor ----
    // Al abrir «Motor y modelo» se mira qué hay instalado y, la primera vez, qué hay publicado.
    function lookAtEngine() {
        if (!visible || (section !== 0 && section !== 6))
            return
        engineManager.refreshInstalled()
        if (engineManager.manifestState === "idle" && settings.engineManifest !== "")
            engineManager.check()
    }
    readonly property bool engineBusy: engineManager.state === "downloading" || engineManager.state === "verifying"
    // Un motor recién instalado cambia los ajustes: el campo lo sigue.
    Connections {
        target: view.settings
        function onEngineChanged() {
            runtimeField.text = view.settings.runtimePath
            modelField.text = view.settings.modelPath
        }
    }
    Component.onCompleted: load()

    // ---- Modelos ----
    // Qué sección es la de modelos (su página en `sections` de Main.qml).
    readonly property int modelsSection: 1
    property string modelsNote: ""
    // La pestaña de la biblioteca: «text» (modelos de chat) o «image».
    property string libraryKind: "text"
    // El modelo del catálogo que está abierto (su id), o ninguno.
    property string openModel: ""
    // Los modelos de cada pestaña. Uno de la carpeta que el catálogo no conoce es de texto.
    // La pestaña de los modelos bajados, en Motor y modelo.
    property string installedKind: "text"
    readonly property var libraryInstalled: models.installed.filter(m => (m.kind === "image" ? "image" : "text") === installedKind)
    readonly property var libraryCatalog: models.catalog.filter(m => m.kind === libraryKind)
    // Los modelos de imagen que hay en la carpeta, para elegir uno en Motor y modelo.
    readonly property var imageModels: models.installed.filter(m => m.kind === "image")
    // Y los de texto, para el modelo de chat. Uno que el catálogo no conoce es de texto.
    readonly property var textModels: models.installed.filter(m => m.kind !== "image")
    readonly property bool spanish: settings.language === "es"
                                    || (settings.language === "" && Qt.locale().name.startsWith("es"))

    // Al abrir Modelos o Motor y modelo (donde se eligen los bajados) se mira la
    // carpeta y, la primera vez, el catálogo, que da sus nombres y su tipo.
    function lookAtModels() {
        if (!visible || (section !== modelsSection && section !== 0))
            return
        models.refreshInstalled()
        if (models.catalogState === "idle" && settings.catalogUrl !== "")
            models.refreshCatalog()
    }
    function gigabytes(bytes) {
        return qsTr("%1 GB").arg((bytes / 1073741824).toLocaleString(Qt.locale(), "f", 1))
    }
    function megabytes(bytes) {
        return qsTr("%1 MB").arg(Math.max(1, Math.round(bytes / 1048576)).toLocaleString(Qt.locale(), "f", 0))
    }
    function samePath(a, b) {
        const clean = p => String(p).replace(/\\/g, "/").toLowerCase()
        return a !== "" && b !== "" && clean(a) === clean(b)
    }
    // Lo que se dice de un modelo con la variante `v` elegida.
    function modelFacts(m, v) {
        let facts = []
        if (m.parameters !== "") facts.push(m.parameters)
        if (v.quantization !== "") facts.push(v.quantization)
        // Visión, herramientas y pensar van como iconos junto al nombre.
        if (m.kind === "image") facts.push(qsTr("creates images"))
        else if (!m.vision) facts.push(qsTr("text only"))
        facts.push(gigabytes(v.size))
        if (v.vramGb > 0) facts.push(qsTr("made for %1 GB of VRAM").arg(number(v.vramGb)))
        if (v.memoryGb > 0) facts.push(qsTr("needs about %1 GB of memory").arg(number(v.memoryGb)))
        if (v.minEngine !== "") facts.push(qsTr("engine %1 or later").arg(v.minEngine))
        return facts.join(" · ")
    }
    // El nombre de un modelo de la carpeta: el del catálogo con su variante o el fichero.
    function installedName(m) {
        const variant = spanish ? m.variantEs : m.variantEn
        return m.catalogName === "" ? m.file : variant === "" ? m.catalogName : m.catalogName + " · " + variant
    }
    function number(x) {
        return Number.isInteger(x) ? x.toLocaleString(Qt.locale(), "f", 0) : x.toLocaleString(Qt.locale(), "f", 1)
    }
    // La variante elegida de cada modelo (id del modelo → clave). La lista del
    // catálogo se rehace con cada aviso de progreso, así que se guarda aquí.
    property var variantChoice: ({})
    function chosenVariant(m) {
        const key = variantChoice[m.id]
        for (const v of m.variants)
            if (v.key === key)
                return v
        for (const v of m.variants)
            if (v.key === m.preferred)
                return v
        return m.variants[0]
    }
    function chooseVariant(m, key) {
        let choice = Object.assign({}, variantChoice)
        choice[m.id] = key
        variantChoice = choice
    }
    // Lo que se dice de la VRAM de la tarjeta frente a las variantes del modelo.
    function fitNote(m) {
        if (models.vramGb <= 0 || !m.variants.some(v => v.vramGb > 0))
            return ""
        const vram = number(Math.round(models.vramGb * 10) / 10)
        if (!m.fits)
            return m.variants.length > 1
                ? qsTr("None of its versions fits in your graphics card (%1 GB): the smallest may run slowly or not load.").arg(vram)
                : qsTr("It does not fit in your graphics card (%1 GB): it may run slowly or not load.").arg(vram)
        if (m.variants.length < 2)
            return ""
        const best = m.variants.find(v => v.recommended)
        return qsTr("Recommended for your graphics card (%1 GB): %2.").arg(vram).arg(spanish ? best.nameEs : best.nameEn)
    }
    // Carga ese modelo con el motor y el contexto de ahora. Uno de imagen no se
    // carga: queda elegido como modelo de imagen.
    function useModel(path) {
        modelsNote = ""
        if (models.kindOf(path) === "image") {
            settings.imageModelPath = path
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
        onAccepted: view.settings.modelsFolder = view.settings.localPath(selectedFolder)
    }
    Dialog {
        id: confirmModelDelete
        objectName: "confirmModelDelete"
        property string file: ""
        title: qsTr("Delete model")
        modal: true
        anchors.centerIn: parent
        width: Math.max(280, Math.min(440, view.width - 48))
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
                    view.modelsNote = view.models.remove(confirmModelDelete.file)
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

    Dialog {
        id: confirmForgetAll
        objectName: "confirmForgetAll"
        title: qsTr("Forget everything")
        modal: true
        anchors.centerIn: parent
        width: Math.max(280, Math.min(440, view.width - 48))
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
                    if (view.memory) view.memory.forgetAll()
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

    FileDialog {
        id: runtimeDialog
        title: qsTr("Choose the engine")
        onAccepted: runtimeField.text = view.settings.localPath(selectedFile)
    }
    FileDialog {
        id: modelDialog
        title: qsTr("Choose the model")
        nameFilters: [qsTr("HNF models") + " (*.hnf)", qsTr("All files") + " (*)"]
        onAccepted: modelField.text = view.settings.localPath(selectedFile)
    }

    // ---- Piezas ----

    // Una página: se desplaza si no cabe y centra su columna.
    component Page: ScrollView {
        id: page
        default property alias content: pageColumn.data
        contentWidth: availableWidth
        contentHeight: pageColumn.implicitHeight + 64
        clip: true
        ColumnLayout {
            id: pageColumn
            objectName: "settingsColumn"
            y: 24
            width: Math.min(view.columnWidth, page.availableWidth - 48)
            x: Math.round((page.availableWidth - width) / 2)
            spacing: 12
        }
    }

    // Un grupo: su título (con sitio a la derecha para un botón) y una tarjeta
    // con sus filas.
    component Group: ColumnLayout {
        id: group
        property string title: ""
        default property alias rows: groupRows.data
        property alias actions: groupActions.data
        Layout.fillWidth: true
        Layout.topMargin: 10
        spacing: 10
        RowLayout {
            visible: group.title !== ""
            Layout.fillWidth: true
            spacing: 8
            Label {
                text: group.title
                Layout.fillWidth: true
                leftPadding: 2
                font.pixelSize: view.fontSize + 2
                font.weight: Font.Medium
                color: Theme.text
            }
            RowLayout {
                id: groupActions
                spacing: 8
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: groupRows.implicitHeight
            radius: 10
            color: Theme.card
            border.width: Theme.light ? 1 : 0
            border.color: Theme.hairline
            Column {
                id: groupRows
                width: parent.width
            }
        }
    }

    // Una fila de una tarjeta: nombre y explicación a la izquierda, los
    // controles a la derecha, y debajo lo que no cabe al lado. Entre filas,
    // una raya.
    component SettingRow: Item {
        id: row
        property string title: ""
        property string description: ""
        // Para las pruebas: el nombre de la línea de la explicación.
        property string descriptionName: ""
        property color descriptionColor: Theme.textMuted
        default property alias controls: rowControls.data
        // Lo que va pegado al título, a su derecha (los iconos de un modelo).
        property alias titleExtras: rowTitleExtras.data
        property alias below: rowBelow.data
        width: parent ? parent.width : 0
        implicitHeight: rowColumn.implicitHeight + 28
        Rectangle {
            visible: !row.Positioner.isFirstItem
            x: 16
            width: parent.width - 32
            height: 1
            color: Theme.hairline
        }
        ColumnLayout {
            id: rowColumn
            x: 16
            y: 14
            width: parent.width - 32
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                spacing: 16
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    RowLayout {
                        visible: row.title !== ""
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            Layout.maximumWidth: parent.width - rowTitleExtras.width - 8
                            text: row.title
                            wrapMode: Text.Wrap
                            font.pixelSize: view.fontSize + 1
                            color: Theme.text
                        }
                        Row {
                            id: rowTitleExtras
                            spacing: 6
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Label {
                        objectName: row.descriptionName
                        visible: row.description !== ""
                        Layout.fillWidth: true
                        text: row.description
                        wrapMode: Text.Wrap
                        font.pixelSize: view.fontSmall
                        color: row.descriptionColor
                    }
                }
                RowLayout {
                    id: rowControls
                    spacing: 8
                }
            }
            ColumnLayout {
                id: rowBelow
                Layout.fillWidth: true
                Layout.topMargin: implicitHeight > 0 ? 10 : 0
                spacing: 6
            }
        }
    }

    // Un icono de lo que sabe hacer un modelo, con su nombre al pasar por encima.
    component Ability: Rectangle {
        id: ability
        property string icon: ""
        property string tip: ""
        width: 24
        height: 24
        radius: 12
        color: Theme.control
        HxIcon {
            anchors.centerIn: parent
            name: ability.icon
            size: 13
            tone: Theme.textMuted
        }
        HoverHandler { id: abilityHover }
        ToolTip.visible: abilityHover.hovered
        ToolTip.text: ability.tip
        ToolTip.delay: 300
    }

    // El icono de un modelo: su inicial sobre un cuadrado, o el de imagen.
    component ModelTile: Rectangle {
        property string name: ""
        property bool image: false
        Layout.preferredWidth: 40
        Layout.preferredHeight: 40
        radius: 10
        color: Theme.control
        Label {
            anchors.centerIn: parent
            visible: !parent.image
            text: parent.name.charAt(0).toUpperCase()
            font.pixelSize: view.fontSize + 4
            font.weight: Font.DemiBold
            color: Theme.accent
        }
        HxIcon {
            anchors.centerIn: parent
            visible: parent.image
            name: "image"
            size: 20
            tone: Theme.accent
        }
    }

    // Unas opciones de las que se elige una, juntas en una píldora.
    component SegmentBar: Rectangle {
        default property alias segments: segmentRow.data
        implicitWidth: segmentRow.implicitWidth + 6
        implicitHeight: segmentRow.implicitHeight + 6
        radius: Theme.radius
        color: Theme.control
        Row {
            id: segmentRow
            anchors.centerIn: parent
            spacing: 2
        }
    }
    // `checked` dice si es la elegida; no se marca sola al pulsarla.
    component Segment: AbstractButton {
        id: segment
        property string hint: ""
        implicitWidth: segmentLabel.implicitWidth + 26
        implicitHeight: 30
        Accessible.name: text
        ToolTip.text: hint
        ToolTip.visible: hint !== "" && hovered
        ToolTip.delay: 600
        background: Rectangle {
            radius: Theme.radius - 2
            color: segment.checked ? (Theme.light ? Theme.card : Theme.controlHover) : "transparent"
        }
        contentItem: Label {
            id: segmentLabel
            text: segment.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: view.fontSmall
            font.weight: segment.checked ? Font.Medium : Font.Normal
            color: segment.checked ? Theme.accent : segment.hovered ? Theme.text : Theme.textMuted
        }
    }

    // El motor Héctor: la versión instalada, la publicada y su botón.
    component EngineGroup: Group {
        title: qsTr("Héctor engine")
        SettingRow {
            id: engineCard
            objectName: "engineCard"
            readonly property var release: view.engineManager.available
            readonly property bool hasRelease: release.version !== undefined
            readonly property bool inUse: view.engineManager.installedRuntime !== ""
                                          && view.samePath(view.engineManager.installedRuntime, view.settings.runtimePath)
            title: qsTr("Installed version")
            descriptionName: "engineInstalled"
            description: view.engineManager.installedVersion === ""
                         ? qsTr("Not installed on this computer.")
                         : qsTr("Installed: version %1").arg(view.engineManager.installedVersion)
                           + (engineCard.inUse ? " · " + qsTr("in use") : "")

            SettingsButton {
                objectName: "engineAction"
                visible: engineCard.hasRelease && (view.engineManager.updateAvailable || view.engineManager.state === "paused"
                                                   || view.engineManager.state === "failed" || view.engineBusy)
                kind: view.engineBusy ? "plain" : "accent"
                text: view.engineBusy ? qsTr("Pause")
                    : view.engineManager.state === "paused" ? qsTr("Resume")
                    : view.engineManager.state === "failed" ? qsTr("Try again")
                    : view.engineManager.installedVersion === "" ? qsTr("Download and install")
                    : qsTr("Update")
                enabled: view.engineManager.folder !== ""
                onClicked: view.engineBusy ? view.engineManager.pause() : view.engineManager.install()
            }
            SettingsButton {
                objectName: "engineUse"
                visible: view.engineManager.installedRuntime !== "" && !engineCard.inUse && !view.engineBusy
                text: qsTr("Use this engine")
                enabled: view.chat.state !== ChatSession.Generating
                onClicked: view.settings.setEngine(view.engineManager.installedRuntime, view.settings.modelPath,
                                                   view.settings.contextTokens)
            }
            SettingsButton {
                objectName: "engineCheck"
                visible: !view.engineBusy
                text: qsTr("Check for updates")
                enabled: view.engineManager.manifestState !== "loading" && view.settings.engineManifest !== ""
                onClicked: view.engineManager.check()
            }

            below: [
                Note {
                    objectName: "engineAvailable"
                    Layout.fillWidth: true
                    visible: text !== ""
                    color: view.engineManager.manifestState === "error" ? Theme.danger : Theme.textDim
                    text: view.settings.engineManifest === "" ? qsTr("There is no engine published for this computer.")
                        : view.engineManager.manifestState === "loading" ? qsTr("Looking for the published engine…")
                        : view.engineManager.manifestState === "error" ? view.engineManager.manifestError
                        : !engineCard.hasRelease ? ""
                        : view.engineManager.updateAvailable
                          ? qsTr("Version %1 is available (%2).").arg(engineCard.release.version).arg(view.gigabytes(engineCard.release.size))
                            + ((view.spanish ? engineCard.release.notesEs : engineCard.release.notesEn) !== ""
                               ? " " + (view.spanish ? engineCard.release.notesEs : engineCard.release.notesEn) : "")
                        : qsTr("It is the latest version.")
                },
                Progress {
                    visible: view.engineBusy || view.engineManager.state === "paused"
                    fraction: view.engineManager.received / Math.max(1, view.engineManager.total)
                },
                Note {
                    objectName: "engineProgress"
                    Layout.fillWidth: true
                    visible: text !== ""
                    color: view.engineManager.error !== "" && !view.engineBusy ? Theme.danger : Theme.textDim
                    text: view.engineManager.state === "verifying"
                          ? qsTr("Checking what was already downloaded… %1 of %2").arg(view.gigabytes(view.engineManager.received)).arg(view.gigabytes(view.engineManager.total))
                        : view.engineManager.state === "downloading"
                          ? qsTr("Downloading… %1 of %2").arg(view.gigabytes(view.engineManager.received)).arg(view.gigabytes(view.engineManager.total))
                        : view.engineManager.error !== "" ? view.engineManager.error
                        : view.engineManager.state === "paused"
                          ? qsTr("Paused at %1 of %2.").arg(view.gigabytes(view.engineManager.received)).arg(view.gigabytes(view.engineManager.total))
                        : ""
                }
            ]
        }
    }

    component SettingsButton: HxButton {
        font.pixelSize: view.fontSmall
        padding: 6
        leftPadding: 14
        rightPadding: 14
        fill: Theme.control
        fillHover: Theme.controlHover
    }
    component SettingsField: HxField {
        font.pixelSize: view.fontSmall
        padding: 6
        leftPadding: 10
        rightPadding: 10
        fill: Theme.window
        edge: Theme.hairline
    }
    component Note: Label {
        font.pixelSize: view.fontSmall
        color: Theme.textDim
        wrapMode: Text.Wrap
    }
    // Una ruta que se puede seleccionar y copiar.
    component PathText: TextEdit {
        readOnly: true
        selectByMouse: true
        wrapMode: TextEdit.WrapAnywhere
        color: Theme.textMuted
        font.pixelSize: view.fontSmall
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
    }
    // La barra de progreso de una descarga.
    component Progress: Rectangle {
        property real fraction: 0
        Layout.fillWidth: true
        height: 4
        radius: 2
        color: Theme.hairline
        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, parent.fraction))
            height: parent.height
            radius: 2
            color: Theme.accent
        }
    }

    // ---- Cabecera ----
    Rectangle {
        id: header
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 52
        color: "transparent"
        Label {
            objectName: "settingsTitle"
            anchors.verticalCenter: parent.verticalCenter
            x: 24
            text: view.title
            font.pixelSize: view.fontSize + 3
            font.weight: Font.Medium
            color: Theme.text
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.hairline
        }
    }

    StackLayout {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        currentIndex: view.section

        // ---- Motor y modelo ----
        Page {
            // Sin motor instalado, aquí se instala; las actualizaciones, en Actualizaciones.
            EngineGroup {
                objectName: "engineInstall"
                visible: view.engineManager.installedVersion === ""
                         || (view.engineManager.installedRuntime !== "" && !view.samePath(view.engineManager.installedRuntime, view.settings.runtimePath))
            }

            Group {
                title: qsTr("What is loaded")
                SettingRow {
                    title: qsTr("Engine")
                    description: qsTr("The helios_runtime program that runs the model.")
                    SettingsField {
                        id: runtimeField
                        objectName: "settingsRuntime"
                        placeholderText: qsTr("Path to helios_runtime")
                        Layout.preferredWidth: Math.min(380, view.columnWidth * 0.45)
                    }
                    SettingsButton { text: qsTr("Browse…"); onClicked: runtimeDialog.open() }
                }
                SettingRow {
                    id: chatModelRow
                    // Lo que se puede elegir: los de texto de la carpeta y, si no está
                    // en ella (un fichero de otro sitio), el que hay ahora.
                    readonly property var choices: {
                        let list = []
                        for (const m of view.textModels)
                            list.push({ path: m.path, label: view.installedName(m) })
                        const current = modelField.text.trim()
                        if (current !== "" && !list.some(c => view.samePath(c.path, current)))
                            list.push({ path: current, label: current.replace(/\\/g, "/").split("/").pop() })
                        return list
                    }
                    readonly property int chosenIndex: choices.findIndex(c => view.samePath(c.path, modelField.text.trim()))
                    title: qsTr("Chat model")
                    descriptionName: "chatModelNote"
                    descriptionColor: view.chatModelError !== "" ? Theme.danger : Theme.textMuted
                    description: view.chatModelError !== "" ? view.chatModelError
                        : view.textModels.length === 0 && modelField.text === ""
                          ? qsTr("There are no models in the models folder: download one from Models, or choose a file with Browse….")
                          : qsTr("The model you talk to. Changing it reloads it when you save.")
                    // La ruta elegida: el desplegable y «Examinar…» la escriben aquí y
                    // «Guardar y recargar» la lee.
                    SettingsField {
                        id: modelField
                        objectName: "settingsModel"
                        visible: false
                        onTextChanged: view.chatModelError = ""
                    }
                    ComboBox {
                        id: chatModelBox
                        objectName: "settingsChatModel"
                        Layout.preferredWidth: Math.min(380, view.columnWidth * 0.45)
                        font.pixelSize: view.fontSmall
                        model: chatModelRow.choices
                        textRole: "label"
                        valueRole: "path"
                        displayText: currentIndex < 0 ? qsTr("Choose a model") : currentText
                        currentIndex: chatModelRow.chosenIndex
                        onActivated: index => {
                            modelField.text = chatModelRow.choices[index].path
                            currentIndex = Qt.binding(() => chatModelRow.chosenIndex)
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
                        for (const m of view.imageModels)
                            list.push({ path: m.path, label: view.installedName(m) })
                        const current = view.settings.imageModelPath
                        if (current !== "" && !list.some(c => view.samePath(c.path, current)))
                            list.push({ path: current, label: current.replace(/\\/g, "/").split("/").pop() })
                        return list
                    }
                    readonly property int chosenIndex: Math.max(0, choices.findIndex(c => c.path === ""
                        ? view.settings.imageModelPath === "" : view.samePath(c.path, view.settings.imageModelPath)))
                    title: qsTr("Image model")
                    descriptionName: "imageModelNote"
                    description: view.imageModels.length === 0 && view.settings.imageModelPath === ""
                        ? qsTr("There are no image models in the models folder: download one from Models › Image.")
                        : qsTr("Creates the images you ask for in the chat. It is kept apart: changing it does not reload the chat model.")
                    ComboBox {
                        id: imageModelBox
                        objectName: "settingsImageModel"
                        Layout.preferredWidth: Math.min(380, view.columnWidth * 0.45)
                        font.pixelSize: view.fontSmall
                        model: imageModelRow.choices
                        textRole: "label"
                        valueRole: "path"
                        currentIndex: imageModelRow.chosenIndex
                        onActivated: index => {
                            view.settings.imageModelPath = imageModelRow.choices[index].path
                            // Al elegir, el ComboBox suelta el enlace: se vuelve a atar
                            // para que siga a lo elegido en Modelos.
                            currentIndex = Qt.binding(() => imageModelRow.chosenIndex)
                        }
                    }
                }
                SettingRow {
                    title: qsTr("Context")
                    description: !view.draftAuto ? qsTr("How many tokens of conversation the model keeps in mind.")
                        : view.settings.contextTokens === 0 && view.chat.contextLength > 0
                          ? qsTr("%1 tokens with this model").arg(view.chat.contextLength)
                          : qsTr("The engine chooses it from the free memory.")
                    SpinBox {
                        id: contextBox
                        objectName: "settingsContext"
                        visible: !view.draftAuto
                        editable: true
                        from: 1024
                        to: 1048576
                        stepSize: 1024
                        font.pixelSize: view.fontSmall
                    }
                    SegmentBar {
                        Segment {
                            objectName: "settingsContextAuto"
                            text: qsTr("Automatic")
                            checked: view.draftAuto
                            onClicked: view.draftAuto = true
                        }
                        Segment {
                            objectName: "settingsContextFixed"
                            text: qsTr("Fixed")
                            checked: !view.draftAuto
                            onClicked: view.draftAuto = false
                        }
                    }
                }
                SettingRow {
                    title: view.chat.architecture === "" ? qsTr("Nothing loaded.")
                        : qsTr("Loaded now: %1").arg(view.loadedModelName)
                          + " · " + (view.chat.vision ? qsTr("vision") : qsTr("text only"))
                    descriptionName: "settingsUnsaved"
                    descriptionColor: view.engineUnsaved ? Theme.accent : Theme.textMuted
                    description: view.engineUnsaved
                        ? qsTr("Not saved yet: press Save and reload to apply these changes. If you leave, they are lost.")
                        : qsTr("Engine, model and context change together, reloading the model. The conversation on screen is kept.")
                    SettingsButton {
                        objectName: "settingsSave"
                        kind: "accent"
                        text: qsTr("Save and reload")
                        // A media respuesta no se cambia de modelo.
                        enabled: view.chat.state !== ChatSession.Generating
                        onClicked: {
                            // Un modelo de imagen no se carga para conversar.
                            if (view.models.kindOf(modelField.text) === "image") {
                                view.chatModelError = qsTr("That is an image model: it cannot be loaded to chat. Choose it as the image model.")
                                return
                            }
                            view.settings.setEngine(runtimeField.text, modelField.text,
                                                    view.draftAuto ? 0 : contextBox.value)
                        }
                    }
                }
            }
            // Los modelos bajados: aquí se elige cuál se usa para texto y cuál
            // para imagen. Bajarlos es cosa de Modelos (el catálogo).
            Group {
                title: qsTr("Models on this computer")
                actions: SegmentBar {
                    Segment {
                        objectName: "installedText"
                        text: qsTr("Text")
                        hint: qsTr("Models to chat with")
                        checked: view.installedKind === "text"
                        onClicked: view.installedKind = "text"
                    }
                    Segment {
                        objectName: "installedImage"
                        text: qsTr("Image")
                        hint: qsTr("Models that create images")
                        checked: view.installedKind === "image"
                        onClicked: view.installedKind = "image"
                    }
                }
                SettingRow {
                    title: qsTr("Folder")
                    SettingsButton {
                        text: qsTr("Change…")
                        onClicked: modelsFolderDialog.open()
                    }
                    below: PathText {
                        objectName: "modelsFolder"
                        Layout.fillWidth: true
                        text: view.models.folder === "" ? qsTr("None: nothing is being saved to disk.") : view.settings.modelsFolder
                    }
                }
                SettingRow {
                    visible: view.libraryInstalled.length === 0
                    descriptionName: "installedEmpty"
                    description: view.installedKind === "image"
                        ? qsTr("There are no image models in this folder yet. Download one in Models › Image.")
                        : qsTr("There are no models in this folder yet. Download one in Models.")
                    SettingsButton {
                        objectName: "openCatalog"
                        text: qsTr("Open the catalog")
                        onClicked: {
                            view.libraryKind = view.installedKind
                            view.sectionRequested(view.modelsSection)
                        }
                    }
                }
                Repeater {
                    model: view.libraryInstalled
                    // Como en el catálogo: el icono, el nombre y una línea con el
                    // fichero y lo que ocupa; el que está en uso, resaltado.
                    Item {
                        id: installedRow
                        required property var modelData
                        readonly property bool inUse: view.samePath(modelData.path, modelData.kind === "image"
                                                                    ? view.settings.imageModelPath : view.settings.modelPath)
                        // Para las pruebas, como en las demás filas.
                        readonly property string title: view.installedName(modelData)
                        readonly property string description: modelData.file + " · " + view.gigabytes(modelData.size)
                                                              + (inUse ? " · " + qsTr("in use") : "")
                        objectName: "installedModel"
                        width: parent ? parent.width : 0
                        implicitHeight: installedHead.implicitHeight + 32

                        Rectangle {
                            visible: !installedRow.Positioner.isFirstItem
                            x: 16
                            width: parent.width - 32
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
                            x: 16
                            width: parent.width - 32
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 14
                            ModelTile {
                                name: installedRow.title
                                image: installedRow.modelData.kind === "image"
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    text: installedRow.title
                                    elide: Text.ElideRight
                                    font.pixelSize: view.fontSize + 1
                                    font.weight: Font.Medium
                                    color: Theme.text
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: installedRow.modelData.file + " · " + view.gigabytes(installedRow.modelData.size)
                                    elide: Text.ElideMiddle
                                    font.pixelSize: view.fontSmall
                                    color: Theme.textMuted
                                }
                            }
                            // En uso: se dice en el color de acento, no con un botón apagado.
                            Label {
                                visible: installedRow.inUse
                                text: qsTr("In use")
                                font.pixelSize: view.fontSmall
                                color: Theme.accent
                            }
                            SettingsButton {
                                objectName: "useModel"
                                visible: !installedRow.inUse
                                kind: "accent"
                                text: installedRow.inUse ? qsTr("In use") : qsTr("Use")
                                enabled: !installedRow.inUse && (installedRow.modelData.kind === "image"
                                                                 || view.chat.state !== ChatSession.Generating)
                                onClicked: view.useModel(installedRow.modelData.path)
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
            Note {
                visible: view.modelsNote !== ""
                Layout.fillWidth: true
                color: Theme.danger
                text: view.modelsNote
            }

            // Soltar el modelo sin uso: se aplica al momento, sin recargar.
            Group {
                title: qsTr("Memory")
                SettingRow {
                    title: qsTr("Release the model when unused")
                    description: view.settings.unloadMinutes === 0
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
                                checked: view.settings.unloadMinutes === modelData
                                onClicked: view.settings.unloadMinutes = modelData
                            }
                        }
                    }
                }
            }
        }

        // ---- Modelos ----
        Page {
            id: modelsPage
            objectName: "modelsPage"

            Note {
                Layout.fillWidth: true
                leftPadding: 2
                text: qsTr("The catalog: models are downloaded only when you ask, and kept in the models folder. Once downloaded, choose which one is used for text and which for images in Engine and model. Without Internet, the ones already downloaded keep working.")
            }
            // Texto o imagen: cada pestaña con sus modelos, descargas y variantes.
            SegmentBar {
                Segment {
                    objectName: "libraryText"
                    text: qsTr("Text")
                    hint: qsTr("Models to chat with")
                    checked: view.libraryKind === "text"
                    onClicked: view.libraryKind = "text"
                }
                Segment {
                    objectName: "libraryImage"
                    text: qsTr("Image")
                    hint: qsTr("Models that create images")
                    checked: view.libraryKind === "image"
                    onClicked: view.libraryKind = "image"
                }
            }

            // El catálogo.
            Group {
                title: qsTr("Catalog")
                actions: SettingsButton {
                    objectName: "refreshCatalog"
                    text: qsTr("Refresh")
                    enabled: view.models.catalogState !== "loading" && view.settings.catalogUrl !== ""
                    onClicked: view.models.refreshCatalog()
                }
                SettingRow {
                    descriptionName: "gpuNote"
                    description: view.models.vramGb > 0
                        ? qsTr("Your graphics card: %1, %2 GB of VRAM. The catalog recommends the version of each model that fits.")
                          .arg(view.models.gpuName).arg(view.number(Math.round(view.models.vramGb * 10) / 10))
                        : qsTr("The VRAM of your graphics card is not known: choose the version of each model yourself.")
                }
                SettingRow {
                    visible: description !== ""
                    descriptionName: "catalogNote"
                    descriptionColor: view.models.catalogState === "error" ? Theme.danger : Theme.textMuted
                    description: view.settings.catalogUrl === "" ? qsTr("There is no published catalog yet.")
                        : view.models.catalogState === "loading" ? qsTr("Getting the catalog…")
                        : view.models.catalogState === "error" ? view.models.catalogError
                        : view.models.catalogState === "ready" && view.libraryCatalog.length === 0
                          ? (view.libraryKind === "image" ? qsTr("The catalog has no image models yet.") : qsTr("The catalog is empty."))
                        : ""
                }
                Repeater {
                    model: view.libraryCatalog
                    // Una fila por modelo: el icono, el nombre con lo que sabe hacer,
                    // una línea de qué es y, a la derecha, cómo está. Al pulsarla se
                    // abre con sus versiones, los detalles y los botones.
                    Item {
                        id: card
                        required property var modelData
                        readonly property var m: modelData
                        // La variante elegida: los botones y el progreso son de ella.
                        readonly property var v: view.chosenVariant(m)
                        readonly property bool busy: v.state === "downloading" || v.state === "verifying"
                        readonly property bool open: view.openModel === m.id
                        readonly property string about: view.spanish ? m.aboutEs : m.aboutEn
                        // Para las pruebas, como en las demás filas.
                        readonly property string title: m.name
                        readonly property string description: view.modelFacts(m, v)
                        objectName: "catalogModel"
                        width: parent ? parent.width : 0
                        implicitHeight: cardColumn.implicitHeight + 12

                        Rectangle {
                            visible: !card.Positioner.isFirstItem
                            x: 16
                            width: parent.width - 32
                            height: 1
                            color: Theme.hairline
                        }
                        Rectangle {
                            x: 6
                            y: 6
                            width: parent.width - 12
                            height: parent.height - 12
                            radius: 8
                            color: card.open ? Theme.surface : cardHover.hovered ? Theme.surface : "transparent"
                            opacity: card.open ? 1 : 0.7
                        }
                        ColumnLayout {
                            id: cardColumn
                            x: 16
                            y: 6
                            width: parent.width - 32
                            spacing: 0

                            // La cabecera: se pulsa para abrir o cerrar.
                            Item {
                                objectName: "catalogToggle"
                                Layout.fillWidth: true
                                implicitHeight: headRow.implicitHeight + 20
                                HoverHandler { id: cardHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: view.openModel = card.open ? "" : card.m.id }
                                Accessible.role: Accessible.Button
                                Accessible.name: card.m.name

                                RowLayout {
                                    id: headRow
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width
                                    spacing: 14
                                    ModelTile {
                                        name: card.m.name
                                        image: card.m.kind === "image"
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 3
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Label {
                                                Layout.maximumWidth: parent.width - abilities.width - 8
                                                text: card.m.name
                                                elide: Text.ElideRight
                                                font.pixelSize: view.fontSize + 1
                                                font.weight: Font.Medium
                                                color: Theme.text
                                            }
                                            Row {
                                                id: abilities
                                                spacing: 4
                                                Ability { objectName: "abilityVision"; visible: card.m.vision; icon: "eye"; tip: qsTr("Sees images") }
                                                Ability { objectName: "abilityTools"; visible: card.m.tools; icon: "wrench"; tip: qsTr("Uses tools") }
                                                Ability { objectName: "abilityThinking"; visible: card.m.thinking; icon: "brain"; tip: qsTr("Thinks before answering") }
                                            }
                                            Item { Layout.fillWidth: true }
                                        }
                                        // Una línea: qué es (o sus datos si no lo dice); abierta, sus
                                        // datos, y lo que es va entero debajo.
                                        Label {
                                            Layout.fillWidth: true
                                            text: card.open || card.about === "" ? card.description : card.about
                                            elide: Text.ElideRight
                                            maximumLineCount: 1
                                            font.pixelSize: view.fontSmall
                                            color: Theme.textMuted
                                        }
                                    }
                                    // Cómo está la versión elegida.
                                    Label {
                                        objectName: "catalogState"
                                        text: card.busy ? Math.floor(100 * card.v.received / Math.max(1, card.v.size)) + " %"
                                            : card.v.state === "paused" ? qsTr("Paused")
                                            : card.v.state === "installed" ? qsTr("Downloaded")
                                            : view.gigabytes(card.v.size)
                                        font.pixelSize: view.fontSmall
                                        color: card.v.state === "installed" || card.busy ? Theme.accent : Theme.textDim
                                    }
                                    HxIcon {
                                        name: "chevron-down"
                                        size: 16
                                        tone: Theme.textDim
                                        rotation: card.open ? 180 : 0
                                    }
                                }
                            }

                            // Abierta: los datos, las versiones, los avisos y los botones.
                            ColumnLayout {
                                visible: card.open
                                Layout.fillWidth: true
                                Layout.leftMargin: 54
                                Layout.bottomMargin: 14
                                spacing: 8
                                Note {
                                    Layout.fillWidth: true
                                    visible: card.about !== ""
                                    color: Theme.textSoft
                                    text: card.about
                                }
                                // Las variantes del modelo, si tiene más de una.
                                Flow {
                                    Layout.fillWidth: true
                                    visible: card.m.variants.length > 1
                                    spacing: 6
                                    SegmentBar {
                                        Repeater {
                                            model: card.m.variants
                                            Segment {
                                                required property var modelData
                                                objectName: "catalogVariant"
                                                text: (view.spanish ? modelData.nameEs : modelData.nameEn)
                                                      + " · " + view.gigabytes(modelData.size)
                                                      + (modelData.recommended ? " · " + qsTr("recommended") : "")
                                                      + (modelData.state === "installed" ? " · " + qsTr("downloaded") : "")
                                                hint: modelData.recipe
                                                checked: modelData.key === card.v.key
                                                onClicked: view.chooseVariant(card.m, modelData.key)
                                            }
                                        }
                                    }
                                }
                                Note {
                                    objectName: "catalogFit"
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    color: card.m.fits ? Theme.textDim : Theme.danger
                                    text: view.fitNote(card.m)
                                }
                                Note {
                                    Layout.fillWidth: true
                                    visible: card.v.recipe !== ""
                                    text: qsTr("Converted with: %1").arg(card.v.recipe)
                                }
                                // El progreso de la descarga.
                                Progress {
                                    visible: card.busy || card.v.state === "paused"
                                    fraction: card.v.received / Math.max(1, card.v.size)
                                }
                                Note {
                                    objectName: "catalogProgress"
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    color: card.v.error !== "" ? Theme.danger : Theme.textDim
                                    text: card.v.state === "verifying"
                                          ? qsTr("Checking what was already downloaded… %1 of %2").arg(view.gigabytes(card.v.received)).arg(view.gigabytes(card.v.size))
                                        : card.v.state === "downloading"
                                          ? qsTr("Downloading… %1 of %2").arg(view.gigabytes(card.v.received)).arg(view.gigabytes(card.v.size))
                                        : card.v.error !== "" ? card.v.error
                                        : card.v.state === "paused"
                                          ? qsTr("Paused at %1 of %2.").arg(view.gigabytes(card.v.received)).arg(view.gigabytes(card.v.size))
                                        : card.v.state === "installed" ? qsTr("Downloaded.") : ""
                                }
                                RowLayout {
                                    Layout.topMargin: 2
                                    spacing: 8
                                    SettingsButton {
                                        objectName: "catalogAction"
                                        visible: card.v.state !== "installed"
                                        kind: card.busy ? "plain" : "accent"
                                        text: card.busy ? qsTr("Pause")
                                            : card.v.state === "paused" ? qsTr("Resume")
                                            : card.v.state === "failed" ? qsTr("Try again")
                                            : qsTr("Download")
                                        enabled: view.models.folder !== ""
                                        onClicked: card.busy ? view.models.pause(card.v.key) : view.models.download(card.v.key)
                                    }
                                    SettingsButton {
                                        visible: card.v.state === "paused"
                                        text: qsTr("Discard")
                                        onClicked: view.models.discard(card.v.key)
                                    }
                                    // Bajado: se elige en Motor y modelo, no aquí.
                                    SettingsButton {
                                        objectName: "catalogChoose"
                                        visible: card.v.state === "installed"
                                        text: qsTr("Choose in Engine and model")
                                        onClicked: {
                                            view.installedKind = card.m.kind
                                            view.sectionRequested(0)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // De dónde sale el catálogo.
            Group {
                SettingRow {
                    title: qsTr("Catalog address")
                    description: qsTr("A catalog.json with the models that can be downloaded.")
                    SettingsButton {
                        text: qsTr("Save")
                        enabled: catalogField.text.trim() !== view.settings.catalogUrl
                        onClicked: {
                            view.settings.catalogUrl = catalogField.text
                            view.models.refreshCatalog()
                        }
                    }
                    below: SettingsField {
                        id: catalogField
                        objectName: "catalogUrl"
                        Layout.fillWidth: true
                        placeholderText: "https://huggingface.co/…/resolve/main/catalog.json"
                        text: view.settings.catalogUrl
                        onAccepted: view.settings.catalogUrl = text
                    }
                }
            }
        }

        // ---- Conversación ----
        Page {
            Group {
                title: qsTr("Answers")
                SettingRow {
                    title: qsTr("Temperature")
                    description: qsTr("Lower is more predictable, higher more varied. It applies from the next message.")
                    SettingsField {
                        id: temperatureField
                        objectName: "settingsTemperature"
                        visible: view.settings.temperature >= 0
                        placeholderText: qsTr("0 to 2")
                        Layout.preferredWidth: 72
                        horizontalAlignment: TextInput.AlignHCenter
                        // Se aplica según se escribe, si lo escrito vale.
                        onTextChanged: if (!view.loading && view.settings.temperature >= 0 && view.typedTemperature() >= 0)
                                           view.settings.temperature = view.typedTemperature()
                    }
                    SegmentBar {
                        Segment {
                            objectName: "settingsTemperatureDefault"
                            text: qsTr("The engine's")
                            checked: view.settings.temperature < 0
                            onClicked: view.settings.temperature = -1
                        }
                        Segment {
                            objectName: "settingsTemperatureCustom"
                            text: qsTr("Custom")
                            hint: qsTr("0 to 2")
                            checked: view.settings.temperature >= 0
                            onClicked: view.settings.temperature = Math.max(0, view.typedTemperature())
                        }
                    }
                }
            }
        }

        // ---- Web ----
        Page {
            Note {
                Layout.fillWidth: true
                leftPadding: 2
                text: qsTr("The model decides in each message whether it needs to search or read a page; what it searches goes to the search engine chosen here. DuckDuckGo needs nothing, the others need your key or your own server. Keys are kept in a separate file on this computer and are not shown again.")
            }
            Group {
                title: qsTr("Web search")
                SettingRow {
                    title: qsTr("Use the web")
                    descriptionName: "settingsSearchActive"
                    description: !view.settings.webAllowed
                                 ? qsTr("The model does not use the web.")
                                 : view.settings.activeSearchEngine === view.settings.searchEngine
                                 ? qsTr("Searching now with %1.").arg(view.engineName(view.settings.activeSearchEngine))
                                 : qsTr("Searching with DuckDuckGo until you save the %1 %2.")
                                       .arg(view.engineName(view.settings.searchEngine))
                                       .arg(view.settings.searchEngine === "searxng" ? qsTr("server address") : qsTr("key"))
                    // El modelo busca cuando le hace falta, o nunca.
                    SegmentBar {
                        objectName: "settingsWebPill"
                        Segment {
                            objectName: "settingsWebOn"
                            text: qsTr("Auto")
                            hint: qsTr("The model searches when it needs to")
                            checked: view.settings.webAllowed
                            onClicked: view.settings.webAllowed = true
                        }
                        Segment {
                            objectName: "settingsWebOff"
                            text: qsTr("Turned off")
                            hint: qsTr("The model never uses the web")
                            checked: !view.settings.webAllowed
                            onClicked: view.settings.webAllowed = false
                        }
                    }
                }
                SettingRow {
                    title: qsTr("Search with")
                    description: view.engine.about
                    SegmentBar {
                        Repeater {
                            model: view.engines
                            Segment {
                                required property var modelData
                                objectName: "settingsSearch_" + modelData.id
                                text: modelData.name
                                checked: view.settings.searchEngine === modelData.id
                                onClicked: {
                                    view.searchNote = ""
                                    view.settings.searchEngine = modelData.id
                                }
                            }
                        }
                    }
                    below: SettingsButton {
                        objectName: "settingsSearchSite"
                        visible: view.engine.site !== ""
                        kind: "quiet"
                        padding: 3
                        leftPadding: 8
                        rightPadding: 8
                        Layout.leftMargin: -8
                        text: qsTr("Get a key at %1").arg(view.engine.site.replace("https://", "")) + "  ↗"
                        hint: view.engine.site
                        onClicked: Qt.openUrlExternally(view.engine.site)
                    }
                }
                SettingRow {
                    title: view.settings.searchEngine === "duckduckgo" ? "DuckDuckGo"
                         : view.settings.searchEngine === "searxng" ? qsTr("Server") : qsTr("Key")
                    description: view.settings.searchEngine === "duckduckgo" ? qsTr("Make one real search to see that it works")
                               : ""
                    // Lo guardado: cómo acaba la clave (o la dirección), probar y quitar.
                    Label {
                        objectName: "settingsSearchSaved"
                        visible: view.saved
                        text: view.settings.searchCredentialHint(view.settings.searchEngine) + view.credentialTick
                        font.pixelSize: view.fontSmall
                        color: Theme.text
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: 300
                    }
                    SettingsField {
                        id: credentialField
                        objectName: "settingsSearchCredential"
                        visible: view.settings.searchEngine !== "duckduckgo" && !view.saved
                        Layout.preferredWidth: Math.min(320, view.columnWidth * 0.4)
                        echoMode: view.settings.searchEngine === "searxng" ? TextInput.Normal : TextInput.Password
                        placeholderText: view.engine.placeholder
                        onAccepted: view.saveCredential()
                    }
                    SettingsButton {
                        objectName: "settingsSearchSave"
                        visible: credentialField.visible
                        enabled: credentialField.text.trim() !== ""
                        text: qsTr("Save")
                        onClicked: view.saveCredential()
                    }
                    SettingsButton {
                        objectName: "settingsSearchTest"
                        visible: view.saved || view.settings.searchEngine === "duckduckgo"
                        enabled: view.testing === ""
                        text: view.testing === "" ? qsTr("Test") : qsTr("Testing…")
                        hint: qsTr("Make one real search to see that it works")
                        onClicked: {
                            view.searchNote = ""
                            view.testing = view.settings.searchEngine
                            view.settings.testSearch(view.settings.searchEngine)
                        }
                    }
                    SettingsButton {
                        objectName: "settingsSearchRemove"
                        visible: view.saved
                        kind: "quiet"
                        text: qsTr("Remove")
                        onClicked: {
                            view.searchNote = ""
                            view.settings.setSearchCredential(view.settings.searchEngine, "")
                        }
                    }
                    below: Note {
                        objectName: "settingsSearchNote"
                        visible: view.searchNote !== ""
                        Layout.fillWidth: true
                        color: view.searchNoteBad ? Theme.danger : Theme.textMuted
                        text: view.searchNote
                    }
                }
            }
        }

        // ---- Interfaz ----
        Page {
            Group {
                title: qsTr("Appearance")
                SettingRow {
                    title: qsTr("Theme")
                    description: qsTr("The colours of the whole window.")
                    // Cada tema, en pequeño: su ventana con la barra, una burbuja y
                    // el acento, y su nombre debajo.
                    below: Flow {
                        Layout.fillWidth: true
                        spacing: 14
                        Repeater {
                            model: [
                                { id: "graphite", name: qsTr("Graphite") },
                                { id: "black", name: qsTr("Black") },
                                { id: "light", name: qsTr("Light", "theme") }
                            ]
                            AbstractButton {
                                id: themeCard
                                required property var modelData
                                readonly property var colors: Theme.palettes[modelData.id]
                                readonly property bool chosen: view.settings.theme === modelData.id
                                objectName: "settingsTheme_" + modelData.id
                                text: modelData.name
                                implicitWidth: 132
                                implicitHeight: 80 + 8 + view.fontSmall + 6
                                Accessible.name: text
                                onClicked: view.settings.theme = modelData.id
                                contentItem: Column {
                                    spacing: 8
                                    Rectangle {
                                        width: 132
                                        height: 80
                                        radius: 10
                                        color: themeCard.colors.window
                                        border.width: themeCard.chosen ? 2 : 1
                                        border.color: themeCard.chosen ? Theme.accent
                                                      : themeCard.hovered ? Theme.textDim : Theme.hairline
                                        clip: true
                                        Rectangle {
                                            x: 2
                                            y: 2
                                            width: 34
                                            height: parent.height - 4
                                            radius: 8
                                            color: themeCard.colors.sidebar
                                        }
                                        Rectangle {
                                            x: 74
                                            y: 14
                                            width: 46
                                            height: 12
                                            radius: 6
                                            color: themeCard.colors.surface
                                        }
                                        Rectangle {
                                            x: 46
                                            y: 34
                                            width: 60
                                            height: 5
                                            radius: 2
                                            color: themeCard.colors.textSoft
                                        }
                                        Rectangle {
                                            x: 46
                                            y: 44
                                            width: 42
                                            height: 5
                                            radius: 2
                                            color: themeCard.colors.textDim
                                        }
                                        Rectangle {
                                            x: 46
                                            y: 60
                                            width: 74
                                            height: 12
                                            radius: 6
                                            color: themeCard.colors.surface
                                            Rectangle {
                                                anchors.right: parent.right
                                                anchors.rightMargin: 2
                                                anchors.verticalCenter: parent.verticalCenter
                                                width: 16
                                                height: 8
                                                radius: 4
                                                color: Theme.accentIn(themeCard.modelData.id, view.settings.accent)
                                            }
                                        }
                                    }
                                    Label {
                                        width: 132
                                        horizontalAlignment: Text.AlignHCenter
                                        text: themeCard.text
                                        font.pixelSize: view.fontSmall
                                        color: themeCard.chosen ? Theme.accent : Theme.textMuted
                                    }
                                }
                                background: null
                            }
                        }
                    }
                }
                SettingRow {
                    title: qsTr("Accent colour")
                    description: qsTr("For the selection, the main buttons and the links.")
                    // Cada acento, un círculo de su color (el tono del tema puesto)
                    // con su nombre debajo.
                    below: Flow {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [
                                { id: "mint", name: qsTr("Mint") },
                                { id: "blue", name: qsTr("Blue") },
                                { id: "violet", name: qsTr("Violet") },
                                { id: "amber", name: qsTr("Amber") },
                                { id: "rose", name: qsTr("Rose") },
                                { id: "neutral", name: qsTr("Neutral", "accent") }
                            ]
                            AbstractButton {
                                id: accentChip
                                required property var modelData
                                readonly property bool chosen: view.settings.accent === modelData.id
                                readonly property color swatch: Theme.accentIn(Theme.name, modelData.id)
                                objectName: "settingsAccent_" + modelData.id
                                text: modelData.name
                                implicitWidth: 64
                                implicitHeight: 34 + 6 + view.fontSmall + 6
                                Accessible.name: text
                                onClicked: view.settings.accent = modelData.id
                                contentItem: Column {
                                    spacing: 6
                                    Rectangle {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: 34
                                        height: width
                                        radius: width / 2
                                        color: "transparent"
                                        border.width: 2
                                        border.color: accentChip.chosen ? accentChip.swatch
                                                      : accentChip.hovered ? Theme.hairline : "transparent"
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 24
                                            height: width
                                            radius: width / 2
                                            color: accentChip.swatch
                                        }
                                    }
                                    Label {
                                        width: 64
                                        horizontalAlignment: Text.AlignHCenter
                                        text: accentChip.text
                                        font.pixelSize: view.fontSmall
                                        color: accentChip.chosen ? Theme.text : Theme.textMuted
                                    }
                                }
                                background: null
                            }
                        }
                    }
                }
                SettingRow {
                    title: qsTr("Language")
                    description: qsTr("It changes at once, without reloading anything.")
                    SegmentBar {
                        Segment {
                            objectName: "settingsLanguageSystem"
                            text: qsTr("System")
                            checked: view.settings.language === ""
                            onClicked: view.settings.language = ""
                        }
                        Segment {
                            objectName: "settingsLanguageEn"
                            text: "English"
                            checked: view.settings.language === "en"
                            onClicked: view.settings.language = "en"
                        }
                        Segment {
                            objectName: "settingsLanguageEs"
                            text: "Español"
                            checked: view.settings.language === "es"
                            onClicked: view.settings.language = "es"
                        }
                    }
                }
            }
        }

        // ---- Datos ----
        Page {
            Group {
                title: qsTr("Storage")
                SettingRow {
                    title: qsTr("Data folder")
                    description: view.settings.dataFolder === ""
                                 ? qsTr("Nothing is being saved to disk in this session.")
                                 : qsTr("Conversations, their images and these settings are kept in:")
                    below: PathText {
                        objectName: "settingsDataFolder"
                        visible: view.settings.dataFolder !== ""
                        Layout.fillWidth: true
                        color: Theme.text
                        text: view.settings.dataFolder
                    }
                }
            }
        }

        // ---- Actualizaciones ----
        Page {
            Group {
                title: "Hex"
                SettingRow {
                    id: appCard
                    objectName: "appCard"
                    readonly property var release: view.updater.available
                    readonly property bool hasRelease: release.version !== undefined
                    readonly property bool busy: view.updater.state === "downloading" || view.updater.state === "verifying"
                    title: qsTr("This version: %1").arg(view.updater.currentVersion)
                    descriptionName: "appInstalledNote"
                    description: view.updater.installed
                        ? qsTr("Updates install by themselves: Hex closes, updates and opens again. Your conversations and settings are kept.")
                        : Qt.platform.os === "linux"
                        ? qsTr("This copy is not the Hex AppImage: the update opens the new AppImage from the updates folder. This copy is not touched.")
                        : qsTr("This copy was not installed with the installer: the update opens the installer, which puts Hex in its place. This copy is not touched.")

                    SettingsButton {
                        objectName: "appAction"
                        visible: view.updater.updateAvailable
                        kind: appCard.busy ? "plain" : "accent"
                        text: appCard.busy ? qsTr("Pause")
                            : view.updater.state === "ready" ? (view.updater.installed ? qsTr("Restart and update")
                                                                : Qt.platform.os === "linux" ? qsTr("Open the new version") : qsTr("Open the installer"))
                            : view.updater.state === "paused" ? qsTr("Resume")
                            : view.updater.state === "failed" ? qsTr("Try again")
                            : qsTr("Download update")
                        enabled: view.updater.folder !== "" && (view.updater.state !== "ready" || view.chat.state !== ChatSession.Generating)
                        onClicked: appCard.busy ? view.updater.pause()
                            : view.updater.state === "ready" ? view.updater.installNow()
                            : view.updater.download()
                    }
                    SettingsButton {
                        objectName: "appCheck"
                        visible: !appCard.busy
                        text: qsTr("Check for updates")
                        enabled: view.updater.manifestState !== "loading"
                        onClicked: view.updater.check()
                    }

                    below: [
                        Note {
                            objectName: "appAvailable"
                            Layout.fillWidth: true
                            visible: text !== ""
                            color: view.updater.manifestState === "error" ? Theme.danger : Theme.textDim
                            text: view.updater.manifestState === "loading" ? qsTr("Looking for a new version…")
                                : view.updater.manifestState === "error" ? view.updater.manifestError
                                : !appCard.hasRelease ? ""
                                : view.updater.updateAvailable
                                  ? qsTr("Version %1 is available (%2).").arg(appCard.release.version).arg(view.megabytes(appCard.release.size))
                                    + ((view.spanish ? appCard.release.notesEs : appCard.release.notesEn) !== ""
                                       ? " " + (view.spanish ? appCard.release.notesEs : appCard.release.notesEn) : "")
                                : qsTr("It is the latest version.")
                        },
                        Progress {
                            visible: appCard.busy || view.updater.state === "paused"
                            fraction: view.updater.received / Math.max(1, view.updater.total)
                        },
                        Note {
                            objectName: "appProgress"
                            Layout.fillWidth: true
                            visible: text !== ""
                            color: view.updater.error !== "" && !appCard.busy ? Theme.danger : Theme.textDim
                            text: view.updater.state === "verifying"
                                  ? qsTr("Checking what was already downloaded… %1 of %2").arg(view.megabytes(view.updater.received)).arg(view.megabytes(view.updater.total))
                                : view.updater.state === "downloading"
                                  ? qsTr("Downloading… %1 of %2").arg(view.megabytes(view.updater.received)).arg(view.megabytes(view.updater.total))
                                : view.updater.error !== "" ? view.updater.error
                                : view.updater.state === "paused"
                                  ? qsTr("Paused at %1 of %2.").arg(view.megabytes(view.updater.received)).arg(view.megabytes(view.updater.total))
                                : view.updater.state === "ready" ? qsTr("Downloaded and checked. The conversation is saved before closing.")
                                : ""
                        }
                    ]
                }
            }
            EngineGroup {
                objectName: "engineUpdates"
            }
        }

        // ---- Herramientas y Acceso externo: aún sin página ----
        Item {}
        Item {}

        // ---- Personalidad ----
        Page {
            objectName: "personalityPage"
            Note {
                Layout.fillWidth: true
                leftPadding: 2
                text: qsTr("How you want the assistant to be. It goes at the start of every conversation; changes apply from the next new conversation.")
            }
            Group {
                title: qsTr("The assistant")
                SettingRow {
                    title: qsTr("Its name")
                    description: qsTr("Empty: it has no name of its own.")
                    SettingsField {
                        objectName: "settingsAssistantName"
                        Layout.preferredWidth: Math.min(260, view.columnWidth * 0.4)
                        maximumLength: 40
                        placeholderText: qsTr("For example, Hex")
                        text: view.settings.assistantName
                        onEditingFinished: view.settings.assistantName = text.trim()
                    }
                }
                SettingRow {
                    title: qsTr("What to call you")
                    description: qsTr("Empty: it does not use a name for you.")
                    SettingsField {
                        objectName: "settingsUserName"
                        Layout.preferredWidth: Math.min(260, view.columnWidth * 0.4)
                        maximumLength: 40
                        placeholderText: qsTr("Your name")
                        text: view.settings.userName
                        onEditingFinished: view.settings.userName = text.trim()
                    }
                }
                SettingRow {
                    title: qsTr("Tone")
                    description: view.settings.assistantTone === "warm" ? qsTr("Friendly and close, without overdoing it.")
                               : view.settings.assistantTone === "formal" ? qsTr("Polite and careful.")
                               : view.settings.assistantTone === "direct" ? qsTr("Brief and to the point.")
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
                                checked: view.settings.assistantTone === modelData.id
                                onClicked: view.settings.assistantTone = modelData.id
                            }
                        }
                    }
                }
            }
            Group {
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
                                font.pixelSize: view.fontSmall
                                color: Theme.text
                                placeholderText: qsTr("For example: answer briefly unless I ask for detail.")
                                placeholderTextColor: Theme.textDim
                                selectionColor: Theme.accent
                                selectedTextColor: Theme.accentText
                                background: null
                                text: view.settings.assistantInstructions
                                onTextChanged: if (length > 1500) remove(1500, length)
                            }
                        },
                        RowLayout {
                            Layout.fillWidth: true
                            Note {
                                objectName: "settingsInstructionsCount"
                                Layout.fillWidth: true
                                text: qsTr("%1 of %2 characters").arg(instructionsArea.length).arg(1500)
                                    + (instructionsArea.text !== view.settings.assistantInstructions ? " · " + qsTr("not saved") : "")
                            }
                            SettingsButton {
                                objectName: "settingsInstructionsSave"
                                text: qsTr("Save")
                                kind: "accent"
                                enabled: instructionsArea.text !== view.settings.assistantInstructions
                                onClicked: view.settings.assistantInstructions = instructionsArea.text.trim()
                            }
                        }
                    ]
                }
            }
        }

        // ---- Memoria ----
        Page {
            objectName: "memoryPage"
            Note {
                Layout.fillWidth: true
                leftPadding: 2
                text: qsTr("What Hex remembers about you between conversations. It saves something when you ask it to (“remember that…”) or when you write it here. It is kept only on this computer.")
            }
            Group {
                title: qsTr("Memory")
                SettingRow {
                    title: qsTr("Remember between conversations")
                    descriptionName: "settingsMemoryState"
                    description: !view.memory ? qsTr("The memory could not be opened on this computer.")
                               : view.settings.memoryEnabled ? qsTr("New conversations start with what it remembers.")
                               : qsTr("It does not use or save anything. What it already remembers is kept.")
                    descriptionColor: !view.memory ? Theme.danger : Theme.textMuted
                    SegmentBar {
                        objectName: "settingsMemoryPill"
                        enabled: view.memory !== null
                        Segment {
                            objectName: "settingsMemoryOn"
                            text: qsTr("On")
                            checked: view.settings.memoryEnabled
                            onClicked: view.settings.memoryEnabled = true
                        }
                        Segment {
                            objectName: "settingsMemoryOff"
                            text: qsTr("Turned off")
                            checked: !view.settings.memoryEnabled
                            onClicked: view.settings.memoryEnabled = false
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
                            enabled: view.memory !== null
                            placeholderText: qsTr("For example: I am vegetarian")
                            onAccepted: memoryAdd.clicked()
                        }
                        SettingsButton {
                            id: memoryAdd
                            objectName: "settingsMemoryAdd"
                            text: qsTr("Add")
                            enabled: view.memory !== null && memoryNew.text.trim() !== ""
                            onClicked: {
                                if (view.memory.add(memoryNew.text.trim()))
                                    memoryNew.text = ""
                            }
                        }
                    }
                }
            }
            Group {
                title: qsTr("What it remembers")
                actions: SettingsButton {
                    objectName: "settingsMemoryForgetAll"
                    visible: view.memory !== null && view.memory.facts.length > 0
                    text: qsTr("Forget everything")
                    onClicked: confirmForgetAll.open()
                }
                SettingRow {
                    visible: !view.memory || view.memory.facts.length === 0
                    descriptionName: "settingsMemoryEmpty"
                    description: qsTr("Nothing yet.")
                }
                Repeater {
                    objectName: "settingsMemoryList"
                    model: view.memory ? view.memory.facts : []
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
                            onClicked: view.memory.forget(factRow.modelData.id)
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
                                    if (view.memory.edit(factRow.modelData.id, factEdit.text.trim()))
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
    }
}
