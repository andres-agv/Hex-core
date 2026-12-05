import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// Los ajustes, a ventana completa: el menú de secciones va en la barra lateral
// (Main.qml) y aquí se enseña la sección elegida.
//
// Motor, modelo y contexto se editan en borrador y se aplican juntos con su
// botón, porque recargan el modelo. Lo demás se aplica según se cambia.
Item {
    id: view

    required property ChatSession chat
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engineManager
    // Qué sección se enseña: el índice dentro de `sections` de Main.qml.
    property int section: 0
    // Los ajustes se leen con calma: letra y controles algo más grandes que
    // los de la conversación, y con la ventana grande (pantalla completa) todo
    // crece con ella, hasta un tope, en vez de quedarse en una columna pequeña.
    // «Interfaz» crece con la ventana (hasta 1,2) para que se vean bien las
    // miniaturas de los temas; el resto de secciones va a un tamaño fijo, más
    // pequeño. El ancho de la columna es el mismo en todas.
    readonly property int interfaceSection: 4
    readonly property real windowZoom: Math.max(1, Math.min(1.2, width / 1200))
    readonly property real zoom: section === interfaceSection ? windowZoom : 0.9
    readonly property int fontSize: Math.round(15 * zoom)
    readonly property int fontSmall: Math.round(13 * zoom)
    readonly property int columnWidth: Math.min(width - 64, Math.round(900 * windowZoom))

    property bool draftAuto: true
    property bool loading: false

    function load() {
        loading = true
        runtimeField.text = settings.runtimePath
        modelField.text = settings.modelPath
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
        if (!visible || section !== 0)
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
        }
    }
    Component.onCompleted: load()

    // ---- Modelos ----
    // Qué sección es la de modelos (su índice en `sections` de Main.qml).
    readonly property int modelsSection: 1
    property string modelsNote: ""
    readonly property bool spanish: settings.language === "es"
                                    || (settings.language === "" && Qt.locale().name.startsWith("es"))

    // Al abrir la sección se mira la carpeta y, la primera vez, el catálogo.
    function lookAtModels() {
        if (!visible || section !== modelsSection)
            return
        models.refreshInstalled()
        if (models.catalogState === "idle" && settings.catalogUrl !== "")
            models.refreshCatalog()
    }
    function gigabytes(bytes) {
        return qsTr("%1 GB").arg((bytes / 1073741824).toLocaleString(Qt.locale(), "f", 1))
    }
    function samePath(a, b) {
        const clean = p => String(p).replace(/\\/g, "/").toLowerCase()
        return a !== "" && b !== "" && clean(a) === clean(b)
    }
    function modelFacts(m) {
        let facts = []
        if (m.parameters !== "") facts.push(m.parameters)
        if (m.quantization !== "") facts.push(m.quantization)
        facts.push(m.vision ? qsTr("vision") : qsTr("text only"))
        if (m.tools) facts.push(qsTr("tools"))
        if (m.thinking) facts.push(qsTr("thinks"))
        facts.push(gigabytes(m.size))
        if (m.memoryGb > 0) facts.push(qsTr("needs about %1 GB of memory").arg(m.memoryGb.toLocaleString(Qt.locale(), "f", 1)))
        if (m.minEngine !== "") facts.push(qsTr("engine %1 or later").arg(m.minEngine))
        return facts.join(" · ")
    }
    // Carga ese modelo con el motor y el contexto de ahora.
    function useModel(path) {
        modelsNote = ""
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

    component Heading: Label {
        font.pixelSize: Math.round(21 * view.zoom)
        font.weight: Font.Medium
        color: Theme.text
        bottomPadding: 12
    }
    component Caption: Label {
        font.pixelSize: view.fontSize
        color: Theme.textMuted
        Layout.preferredWidth: Math.round(130 * view.zoom)
    }
    component SettingsButton: HxButton {
        font.pixelSize: view.fontSize
        padding: Math.round(8 * view.zoom)
        leftPadding: Math.round(13 * view.zoom)
        rightPadding: Math.round(13 * view.zoom)
    }
    component SettingsField: HxField {
        font.pixelSize: view.fontSize
        padding: Math.round(8 * view.zoom)
        leftPadding: Math.round(11 * view.zoom)
        rightPadding: Math.round(11 * view.zoom)
    }
    component Note: Label {
        font.pixelSize: view.fontSmall
        color: Theme.textDim
        wrapMode: Text.Wrap
    }

    StackLayout {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 36
        // La columna mide 900 como mucho; la página de modelos, que tiene scroll,
        // ocupa todo el ancho para que su barra vaya pegada al borde, y centra
        // su contenido por dentro.
        width: view.section === view.modelsSection ? parent.width : view.columnWidth
        currentIndex: view.section

        // ---- Motor y modelo ----
        ColumnLayout {
            spacing: 18
            Heading { text: qsTr("Engine and model") }

            // El motor Héctor: el instalado y el publicado.
            Rectangle {
                id: engineCard
                objectName: "engineCard"
                Layout.fillWidth: true
                implicitHeight: engineColumn.implicitHeight + 2 * engineColumn.anchors.margins
                radius: Theme.radius
                color: Theme.surface
                readonly property var release: view.engineManager.available
                readonly property bool hasRelease: release.version !== undefined
                readonly property bool inUse: view.engineManager.installedRuntime !== ""
                                              && view.samePath(view.engineManager.installedRuntime, view.settings.runtimePath)

                ColumnLayout {
                    id: engineColumn
                    anchors.fill: parent
                    anchors.margins: Math.round(14 * view.zoom)
                    spacing: 6
                    RowLayout {
                        spacing: 10
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Héctor engine")
                            font.pixelSize: view.fontSize
                            font.weight: Font.Medium
                            color: Theme.text
                        }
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
                    }
                    Note {
                        objectName: "engineInstalled"
                        Layout.fillWidth: true
                        text: view.engineManager.installedVersion === ""
                              ? qsTr("Not installed on this computer.")
                              : qsTr("Installed: version %1").arg(view.engineManager.installedVersion)
                                + (engineCard.inUse ? " · " + qsTr("in use") : "")
                    }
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
                    }
                    Rectangle {
                        visible: view.engineBusy || view.engineManager.state === "paused"
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        height: 4
                        radius: 2
                        color: Theme.hairline
                        Rectangle {
                            width: parent.width * Math.min(1, view.engineManager.received / Math.max(1, view.engineManager.total))
                            height: parent.height
                            radius: 2
                            color: Theme.accent
                        }
                    }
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
                }
            }

            RowLayout {
                spacing: 10
                Caption { text: qsTr("Engine") }
                SettingsField {
                    id: runtimeField
                    objectName: "settingsRuntime"
                    placeholderText: qsTr("Path to helios_runtime")
                    Layout.fillWidth: true
                }
                SettingsButton { text: qsTr("Browse…"); onClicked: runtimeDialog.open() }
            }
            RowLayout {
                spacing: 10
                Caption { text: qsTr("Model") }
                SettingsField {
                    id: modelField
                    objectName: "settingsModel"
                    placeholderText: qsTr("Path to the HNF model")
                    Layout.fillWidth: true
                }
                SettingsButton { text: qsTr("Browse…"); onClicked: modelDialog.open() }
            }
            RowLayout {
                spacing: 10
                Caption { text: qsTr("Context") }
                SettingsButton {
                    objectName: "settingsContextAuto"
                    text: qsTr("Automatic")
                    checked: view.draftAuto
                    onClicked: view.draftAuto = true
                }
                SettingsButton {
                    objectName: "settingsContextFixed"
                    text: qsTr("Fixed")
                    checked: !view.draftAuto
                    onClicked: view.draftAuto = false
                }
                SpinBox {
                    id: contextBox
                    objectName: "settingsContext"
                    visible: !view.draftAuto
                    editable: true
                    from: 1024
                    to: 1048576
                    stepSize: 1024
                    font.pixelSize: view.fontSize
                }
                Note {
                    Layout.fillWidth: true
                    text: !view.draftAuto ? qsTr("tokens")
                        : view.settings.contextTokens === 0 && view.chat.contextLength > 0
                          ? qsTr("%1 tokens with this model").arg(view.chat.contextLength)
                          : qsTr("The engine chooses it from the free memory.")
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.topMargin: 8; height: 1; color: Theme.hairline }

            Note {
                Layout.fillWidth: true
                font.pixelSize: view.fontSize
                color: Theme.textMuted
                text: view.chat.architecture === "" ? qsTr("Nothing loaded.")
                    : qsTr("Loaded now: %1").arg(view.chat.architecture)
                      + " · " + (view.chat.vision ? qsTr("vision") : qsTr("text only"))
            }
            RowLayout {
                spacing: 12
                SettingsButton {
                    objectName: "settingsSave"
                    kind: "accent"
                    text: qsTr("Save and reload")
                    // A media respuesta no se cambia de modelo.
                    enabled: view.chat.state !== ChatSession.Generating
                    onClicked: view.settings.setEngine(runtimeField.text, modelField.text,
                                                       view.draftAuto ? 0 : contextBox.value)
                }
                Note {
                    Layout.fillWidth: true
                    text: qsTr("The conversation on screen is kept.")
                }
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Modelos ----
        ScrollView {
            id: modelsPage
            objectName: "modelsPage"
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: Math.min(view.columnWidth, modelsPage.availableWidth)
                x: Math.round((modelsPage.availableWidth - width) / 2)
                spacing: 18
                Heading { text: qsTr("Models") }
                Note {
                    Layout.fillWidth: true
                    text: qsTr("Models are downloaded from the catalog only when you ask, and kept in the models folder. Without Internet, the ones already downloaded keep working.")
                }
                RowLayout {
                    spacing: 10
                    Caption { text: qsTr("Folder") }
                    TextEdit {
                        objectName: "modelsFolder"
                        Layout.fillWidth: true
                        text: view.models.folder === "" ? qsTr("None: nothing is being saved to disk.") : view.settings.modelsFolder
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        color: Theme.text
                        font.pixelSize: view.fontSize
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                    }
                    SettingsButton {
                        text: qsTr("Change…")
                        onClicked: modelsFolderDialog.open()
                    }
                }

                // Lo que hay en la carpeta.
                Label {
                    text: qsTr("On this computer")
                    font.pixelSize: view.fontSize
                    font.weight: Font.Medium
                    color: Theme.text
                    Layout.topMargin: 6
                }
                Note {
                    visible: view.models.installed.length === 0
                    Layout.fillWidth: true
                    text: qsTr("There are no models in this folder yet.")
                }
                Repeater {
                    model: view.models.installed
                    RowLayout {
                        id: installedRow
                        required property var modelData
                        readonly property bool inUse: view.samePath(modelData.path, view.settings.modelPath)
                        objectName: "installedModel"
                        Layout.fillWidth: true
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: installedRow.modelData.catalogName !== "" ? installedRow.modelData.catalogName
                                                                               : installedRow.modelData.file
                                font.pixelSize: view.fontSize
                                color: Theme.text
                                elide: Text.ElideRight
                            }
                            Note {
                                Layout.fillWidth: true
                                text: installedRow.modelData.file + " · " + view.gigabytes(installedRow.modelData.size)
                                      + (installedRow.inUse ? " · " + qsTr("in use") : "")
                            }
                        }
                        SettingsButton {
                            objectName: "useModel"
                            text: installedRow.inUse ? qsTr("In use") : qsTr("Use")
                            enabled: !installedRow.inUse && view.chat.state !== ChatSession.Generating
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
                Note {
                    visible: view.modelsNote !== ""
                    Layout.fillWidth: true
                    color: Theme.danger
                    text: view.modelsNote
                }

                Rectangle { Layout.fillWidth: true; Layout.topMargin: 6; height: 1; color: Theme.hairline }

                // El catálogo.
                RowLayout {
                    spacing: 10
                    Label {
                        text: qsTr("Catalog")
                        font.pixelSize: view.fontSize
                        font.weight: Font.Medium
                        color: Theme.text
                        Layout.fillWidth: true
                    }
                    SettingsButton {
                        objectName: "refreshCatalog"
                        text: qsTr("Refresh")
                        enabled: view.models.catalogState !== "loading" && view.settings.catalogUrl !== ""
                        onClicked: view.models.refreshCatalog()
                    }
                }
                Note {
                    objectName: "catalogNote"
                    Layout.fillWidth: true
                    visible: text !== ""
                    color: view.models.catalogState === "error" ? Theme.danger : Theme.textDim
                    text: view.settings.catalogUrl === "" ? qsTr("There is no published catalog yet.")
                        : view.models.catalogState === "loading" ? qsTr("Getting the catalog…")
                        : view.models.catalogState === "error" ? view.models.catalogError
                        : view.models.catalogState === "ready" && view.models.catalog.length === 0
                          ? qsTr("The catalog is empty.") : ""
                }
                Repeater {
                    model: view.models.catalog
                    Rectangle {
                        id: card
                        required property var modelData
                        readonly property var m: modelData
                        readonly property bool busy: m.state === "downloading" || m.state === "verifying"
                        objectName: "catalogModel"
                        Layout.fillWidth: true
                        implicitHeight: cardColumn.implicitHeight + 2 * cardColumn.anchors.margins
                        radius: Theme.radius
                        color: Theme.surface

                        ColumnLayout {
                            id: cardColumn
                            anchors.fill: parent
                            anchors.margins: Math.round(14 * view.zoom)
                            spacing: 6
                            RowLayout {
                                spacing: 10
                                Label {
                                    Layout.fillWidth: true
                                    text: card.m.name
                                    font.pixelSize: view.fontSize
                                    font.weight: Font.Medium
                                    color: Theme.text
                                    elide: Text.ElideRight
                                }
                                SettingsButton {
                                    objectName: "catalogAction"
                                    visible: card.m.state !== "installed"
                                    kind: card.busy ? "plain" : "accent"
                                    text: card.busy ? qsTr("Pause")
                                        : card.m.state === "paused" ? qsTr("Resume")
                                        : card.m.state === "failed" ? qsTr("Try again")
                                        : qsTr("Download")
                                    enabled: view.models.folder !== ""
                                    onClicked: card.busy ? view.models.pause(card.m.id) : view.models.download(card.m.id)
                                }
                                SettingsButton {
                                    visible: card.m.state === "paused"
                                    text: qsTr("Discard")
                                    onClicked: view.models.discard(card.m.id)
                                }
                                SettingsButton {
                                    objectName: "catalogUse"
                                    visible: card.m.state === "installed"
                                    readonly property string path: view.models.pathOf(card.m.file)
                                    readonly property bool inUse: view.samePath(path, view.settings.modelPath)
                                    text: inUse ? qsTr("In use") : qsTr("Use")
                                    enabled: !inUse && view.chat.state !== ChatSession.Generating
                                    onClicked: view.useModel(path)
                                }
                            }
                            Note {
                                Layout.fillWidth: true
                                text: view.modelFacts(card.m)
                            }
                            Note {
                                Layout.fillWidth: true
                                visible: text !== ""
                                color: Theme.textSoft
                                text: view.spanish ? card.m.aboutEs : card.m.aboutEn
                            }
                            // El progreso de la descarga.
                            Rectangle {
                                visible: card.busy || card.m.state === "paused"
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                height: 4
                                radius: 2
                                color: Theme.hairline
                                Rectangle {
                                    width: parent.width * Math.min(1, card.m.received / Math.max(1, card.m.size))
                                    height: parent.height
                                    radius: 2
                                    color: Theme.accent
                                }
                            }
                            Note {
                                objectName: "catalogProgress"
                                Layout.fillWidth: true
                                visible: text !== ""
                                color: card.m.error !== "" ? Theme.danger : Theme.textDim
                                text: card.m.state === "verifying"
                                      ? qsTr("Checking what was already downloaded… %1 of %2").arg(view.gigabytes(card.m.received)).arg(view.gigabytes(card.m.size))
                                    : card.m.state === "downloading"
                                      ? qsTr("Downloading… %1 of %2").arg(view.gigabytes(card.m.received)).arg(view.gigabytes(card.m.size))
                                    : card.m.error !== "" ? card.m.error
                                    : card.m.state === "paused"
                                      ? qsTr("Paused at %1 of %2.").arg(view.gigabytes(card.m.received)).arg(view.gigabytes(card.m.size))
                                    : card.m.state === "installed" ? qsTr("Downloaded.") : ""
                            }
                        }
                    }
                }

                // De dónde sale el catálogo.
                RowLayout {
                    spacing: 10
                    Layout.topMargin: 6
                    Caption { text: qsTr("Catalog address"); Layout.preferredWidth: implicitWidth }
                    SettingsField {
                        id: catalogField
                        objectName: "catalogUrl"
                        Layout.fillWidth: true
                        placeholderText: "https://huggingface.co/…/resolve/main/catalog.json"
                        text: view.settings.catalogUrl
                        onAccepted: view.settings.catalogUrl = text
                    }
                    SettingsButton {
                        text: qsTr("Save")
                        enabled: catalogField.text.trim() !== view.settings.catalogUrl
                        onClicked: {
                            view.settings.catalogUrl = catalogField.text
                            view.models.refreshCatalog()
                        }
                    }
                }
                Item { Layout.preferredHeight: 24 }
            }
        }

        // ---- Conversación ----
        ColumnLayout {
            spacing: 18
            Heading { text: qsTr("Conversation") }
            RowLayout {
                spacing: 10
                Caption { text: qsTr("Temperature") }
                SettingsButton {
                    objectName: "settingsTemperatureDefault"
                    text: qsTr("The engine's")
                    checked: view.settings.temperature < 0
                    onClicked: view.settings.temperature = -1
                }
                SettingsButton {
                    objectName: "settingsTemperatureCustom"
                    text: qsTr("Custom")
                    checked: view.settings.temperature >= 0
                    onClicked: view.settings.temperature = Math.max(0, view.typedTemperature())
                }
                SettingsField {
                    id: temperatureField
                    objectName: "settingsTemperature"
                    visible: view.settings.temperature >= 0
                    Layout.preferredWidth: Math.round(80 * view.zoom)
                    // Se aplica según se escribe, si lo escrito vale.
                    onTextChanged: if (!view.loading && view.settings.temperature >= 0 && view.typedTemperature() >= 0)
                                       view.settings.temperature = view.typedTemperature()
                }
                Note {
                    visible: view.settings.temperature >= 0
                    text: qsTr("0 to 2")
                }
                Item { Layout.fillWidth: true }
            }
            Note {
                Layout.fillWidth: true
                text: qsTr("Lower is more predictable, higher more varied. It applies from the next message.")
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Web ----
        ColumnLayout {
            spacing: 18
            Heading {
                text: qsTr("Web search")
            }
            Note {
                Layout.fillWidth: true
                text: qsTr("The model decides in each message whether it needs to search or read a page; what it searches goes to the search engine chosen here. DuckDuckGo needs nothing, the others need your key or your own server. Keys are kept in a separate file on this computer and are not shown again.")
            }
            RowLayout {
                spacing: 10
                Caption { text: qsTr("Use the web") }
                // Una píldora con las dos posiciones: el modelo busca cuando le
                // hace falta, o nunca.
                Rectangle {
                    objectName: "settingsWebPill"
                    implicitWidth: webPill.implicitWidth + 6
                    implicitHeight: 36
                    radius: height / 2
                    color: Theme.surface
                    Row {
                        id: webPill
                        anchors.centerIn: parent
                        spacing: 2
                        Repeater {
                            model: [
                                { name: "settingsWebOn", text: qsTr("Auto"), on: true,
                                  hint: qsTr("The model searches when it needs to") },
                                { name: "settingsWebOff", text: qsTr("Turned off"), on: false,
                                  hint: qsTr("The model never uses the web") }
                            ]
                            AbstractButton {
                                id: segment
                                required property var modelData
                                objectName: modelData.name
                                readonly property bool chosen: view.settings.webAllowed === modelData.on
                                text: modelData.text
                                implicitWidth: segmentLabel.implicitWidth + Math.round(30 * view.zoom)
                                implicitHeight: Math.round(32 * view.zoom)
                                Accessible.name: text
                                ToolTip.text: modelData.hint
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                                onClicked: view.settings.webAllowed = modelData.on
                                background: Rectangle {
                                    radius: height / 2
                                    color: segment.chosen ? Theme.surfaceHover : "transparent"
                                }
                                contentItem: Label {
                                    id: segmentLabel
                                    text: segment.text
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    font.pixelSize: view.fontSize
                                    color: segment.chosen ? Theme.accent : segment.hovered ? Theme.text : Theme.textMuted
                                }
                            }
                        }
                    }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                spacing: 10
                Caption { text: qsTr("Search with") }
                Repeater {
                    model: view.engines
                    SettingsButton {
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
                Item { Layout.fillWidth: true }
            }
            Note {
                objectName: "settingsSearchActive"
                Layout.fillWidth: true
                font.pixelSize: view.fontSize
                color: Theme.textMuted
                text: !view.settings.webAllowed
                      ? qsTr("The model does not use the web.")
                      : view.settings.activeSearchEngine === view.settings.searchEngine
                      ? qsTr("Searching now with %1.").arg(view.engineName(view.settings.activeSearchEngine))
                      : qsTr("Searching with DuckDuckGo until you save the %1 %2.")
                            .arg(view.engineName(view.settings.searchEngine))
                            .arg(view.settings.searchEngine === "searxng" ? qsTr("server address") : qsTr("key"))
            }
            Note {
                Layout.fillWidth: true
                text: view.engine.about
            }
            SettingsButton {
                objectName: "settingsSearchSite"
                visible: view.engine.site !== ""
                kind: "quiet"
                padding: 3
                leftPadding: 8
                rightPadding: 8
                font.pixelSize: view.fontSmall
                text: qsTr("Get a key at %1").arg(view.engine.site.replace("https://", ""))
                hint: view.engine.site
                onClicked: Qt.openUrlExternally(view.engine.site)
            }
            RowLayout {
                spacing: 10
                Caption {
                    text: view.settings.searchEngine === "searxng" ? qsTr("Server") : qsTr("Key")
                    visible: view.settings.searchEngine !== "duckduckgo"
                }
                // Lo guardado: cómo acaba la clave (o la dirección), probar y quitar.
                Label {
                    objectName: "settingsSearchSaved"
                    visible: view.saved
                    text: view.settings.searchCredentialHint(view.settings.searchEngine) + view.credentialTick
                    font.pixelSize: view.fontSize
                    color: Theme.text
                    elide: Text.ElideMiddle
                    Layout.maximumWidth: Math.round(340 * view.zoom)
                }
                SettingsField {
                    id: credentialField
                    objectName: "settingsSearchCredential"
                    visible: view.settings.searchEngine !== "duckduckgo" && !view.saved
                    Layout.preferredWidth: Math.round(340 * view.zoom)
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
                Item { Layout.fillWidth: true }
            }
            Note {
                objectName: "settingsSearchNote"
                visible: view.searchNote !== ""
                Layout.fillWidth: true
                font.pixelSize: view.fontSize
                color: view.searchNoteBad ? Theme.danger : Theme.textMuted
                text: view.searchNote
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Interfaz ----
        ColumnLayout {
            spacing: 18
            Heading { text: qsTr("Interface") }
            RowLayout {
                spacing: 10
                Caption {
                    text: qsTr("Theme")
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 6
                }
                // Cada tema, en pequeño: su ventana con la barra, una burbuja y
                // el acento, y su nombre debajo.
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
                        // La miniatura, algo mayor que su dibujo (132×80) y creciendo con la ventana.
                        readonly property real size: 1.08 * view.zoom
                        implicitWidth: Math.round(132 * size)
                        implicitHeight: Math.round(80 * size) + 10 + view.fontSize + 6
                        Accessible.name: text
                        onClicked: view.settings.theme = modelData.id
                        contentItem: Column {
                            spacing: 10
                            Item {
                                width: Math.round(132 * themeCard.size)
                                height: Math.round(80 * themeCard.size)
                            Rectangle {
                                scale: themeCard.size
                                transformOrigin: Item.TopLeft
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
                            }
                            Label {
                                width: Math.round(132 * themeCard.size)
                                horizontalAlignment: Text.AlignHCenter
                                text: themeCard.text
                                font.pixelSize: view.fontSize
                                color: themeCard.chosen ? Theme.accent : Theme.textMuted
                            }
                        }
                        background: null
                    }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                spacing: 10
                Caption {
                    text: qsTr("Accent colour")
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 6
                }
                // Cada acento, un círculo de su color (el tono del tema puesto)
                // con su nombre debajo.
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
                        implicitWidth: Math.round(70 * view.zoom)
                        implicitHeight: Math.round(38 * view.zoom) + 6 + view.fontSmall + 6
                        Accessible.name: text
                        onClicked: view.settings.accent = modelData.id
                        contentItem: Column {
                            spacing: 8
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: Math.round(38 * view.zoom)
                                height: width
                                radius: width / 2
                                color: "transparent"
                                border.width: 2
                                border.color: accentChip.chosen ? accentChip.swatch
                                              : accentChip.hovered ? Theme.hairline : "transparent"
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: Math.round(28 * view.zoom)
                                    height: width
                                    radius: width / 2
                                    color: accentChip.swatch
                                }
                            }
                            Label {
                                width: Math.round(70 * view.zoom)
                                horizontalAlignment: Text.AlignHCenter
                                text: accentChip.text
                                font.pixelSize: view.fontSmall
                                color: accentChip.chosen ? Theme.text : Theme.textMuted
                            }
                        }
                        background: null
                    }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                spacing: 10
                Caption { text: qsTr("Language") }
                SettingsButton {
                    objectName: "settingsLanguageSystem"
                    text: qsTr("System")
                    checked: view.settings.language === ""
                    onClicked: view.settings.language = ""
                }
                SettingsButton {
                    objectName: "settingsLanguageEn"
                    text: "English"
                    checked: view.settings.language === "en"
                    onClicked: view.settings.language = "en"
                }
                SettingsButton {
                    objectName: "settingsLanguageEs"
                    text: "Español"
                    checked: view.settings.language === "es"
                    onClicked: view.settings.language = "es"
                }
                Item { Layout.fillWidth: true }
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Datos ----
        ColumnLayout {
            spacing: 18
            Heading { text: qsTr("Data") }
            Note {
                Layout.fillWidth: true
                font.pixelSize: view.fontSize
                color: Theme.textMuted
                text: view.settings.dataFolder === ""
                      ? qsTr("Nothing is being saved to disk in this session.")
                      : qsTr("Conversations, their images and these settings are kept in:")
            }
            TextEdit {
                objectName: "settingsDataFolder"
                visible: view.settings.dataFolder !== ""
                Layout.fillWidth: true
                text: view.settings.dataFolder
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                color: Theme.text
                font.pixelSize: view.fontSize
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
            }
            Item { Layout.fillHeight: true }
        }
    }
}
