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
    // Qué sección se enseña: el índice dentro de `sections` de Main.qml.
    property int section: 0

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

    onVisibleChanged: if (visible) load()
    Component.onCompleted: load()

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
        font.pixelSize: 18
        font.weight: Font.Medium
        color: Theme.text
        bottomPadding: 8
    }
    component Caption: Label {
        font.pixelSize: Theme.fontSize
        color: Theme.textMuted
        Layout.preferredWidth: 110
    }
    component Note: Label {
        font.pixelSize: Theme.fontSmall
        color: Theme.textDim
        wrapMode: Text.Wrap
    }

    StackLayout {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 28
        width: Math.min(parent.width - 48, Theme.readingWidth)
        currentIndex: view.section

        // ---- Motor y modelo ----
        ColumnLayout {
            spacing: 12
            Heading { text: qsTr("Engine and model") }

            RowLayout {
                spacing: 8
                Caption { text: qsTr("Engine") }
                HxField {
                    id: runtimeField
                    objectName: "settingsRuntime"
                    placeholderText: qsTr("Path to helios_runtime")
                    Layout.fillWidth: true
                }
                HxButton { text: qsTr("Browse…"); onClicked: runtimeDialog.open() }
            }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Model") }
                HxField {
                    id: modelField
                    objectName: "settingsModel"
                    placeholderText: qsTr("Path to the HNF model")
                    Layout.fillWidth: true
                }
                HxButton { text: qsTr("Browse…"); onClicked: modelDialog.open() }
            }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Context") }
                HxButton {
                    objectName: "settingsContextAuto"
                    text: qsTr("Automatic")
                    checked: view.draftAuto
                    onClicked: view.draftAuto = true
                }
                HxButton {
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
                font.pixelSize: Theme.fontSize
                color: Theme.textMuted
                text: view.chat.architecture === "" ? qsTr("Nothing loaded.")
                    : qsTr("Loaded now: %1").arg(view.chat.architecture)
                      + " · " + (view.chat.vision ? qsTr("vision") : qsTr("text only"))
            }
            RowLayout {
                spacing: 12
                HxButton {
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

        // ---- Conversación ----
        ColumnLayout {
            spacing: 12
            Heading { text: qsTr("Conversation") }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Temperature") }
                HxButton {
                    objectName: "settingsTemperatureDefault"
                    text: qsTr("The engine's")
                    checked: view.settings.temperature < 0
                    onClicked: view.settings.temperature = -1
                }
                HxButton {
                    objectName: "settingsTemperatureCustom"
                    text: qsTr("Custom")
                    checked: view.settings.temperature >= 0
                    onClicked: view.settings.temperature = Math.max(0, view.typedTemperature())
                }
                HxField {
                    id: temperatureField
                    objectName: "settingsTemperature"
                    visible: view.settings.temperature >= 0
                    Layout.preferredWidth: 80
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
            spacing: 12
            Heading {
                text: qsTr("Web search")
            }
            Note {
                Layout.fillWidth: true
                text: qsTr("The model decides in each message whether it needs to search or read a page; what it searches goes to the search engine chosen here. DuckDuckGo needs nothing, the others need your key or your own server. Keys are kept in a separate file on this computer and are not shown again.")
            }
            RowLayout {
                spacing: 8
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
                                implicitWidth: segmentLabel.implicitWidth + 30
                                implicitHeight: 30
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
                                    font.pixelSize: Theme.fontSize
                                    color: segment.chosen ? Theme.accent : segment.hovered ? Theme.text : Theme.textMuted
                                }
                            }
                        }
                    }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Search with") }
                Repeater {
                    model: view.engines
                    HxButton {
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
                font.pixelSize: Theme.fontSize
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
            HxButton {
                objectName: "settingsSearchSite"
                visible: view.engine.site !== ""
                kind: "quiet"
                padding: 3
                leftPadding: 8
                rightPadding: 8
                font.pixelSize: Theme.fontSmall
                text: qsTr("Get a key at %1").arg(view.engine.site.replace("https://", ""))
                hint: view.engine.site
                onClicked: Qt.openUrlExternally(view.engine.site)
            }
            RowLayout {
                spacing: 8
                Caption {
                    text: view.settings.searchEngine === "searxng" ? qsTr("Server") : qsTr("Key")
                    visible: view.settings.searchEngine !== "duckduckgo"
                }
                // Lo guardado: cómo acaba la clave (o la dirección), probar y quitar.
                Label {
                    objectName: "settingsSearchSaved"
                    visible: view.saved
                    text: view.settings.searchCredentialHint(view.settings.searchEngine) + view.credentialTick
                    font.pixelSize: Theme.fontSize
                    color: Theme.text
                    elide: Text.ElideMiddle
                    Layout.maximumWidth: 340
                }
                HxField {
                    id: credentialField
                    objectName: "settingsSearchCredential"
                    visible: view.settings.searchEngine !== "duckduckgo" && !view.saved
                    Layout.preferredWidth: 340
                    echoMode: view.settings.searchEngine === "searxng" ? TextInput.Normal : TextInput.Password
                    placeholderText: view.engine.placeholder
                    onAccepted: view.saveCredential()
                }
                HxButton {
                    objectName: "settingsSearchSave"
                    visible: credentialField.visible
                    enabled: credentialField.text.trim() !== ""
                    text: qsTr("Save")
                    onClicked: view.saveCredential()
                }
                HxButton {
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
                HxButton {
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
                font.pixelSize: Theme.fontSize
                color: view.searchNoteBad ? Theme.danger : Theme.textMuted
                text: view.searchNote
            }
            Item { Layout.fillHeight: true }
        }

        // ---- Interfaz ----
        ColumnLayout {
            spacing: 12
            Heading { text: qsTr("Interface") }
            RowLayout {
                spacing: 8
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
                        implicitWidth: 132
                        implicitHeight: 112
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
                                font.pixelSize: Theme.fontSize
                                color: themeCard.chosen ? Theme.accent : Theme.textMuted
                            }
                        }
                        background: null
                    }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                spacing: 8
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
                        implicitWidth: 64
                        implicitHeight: 62
                        Accessible.name: text
                        onClicked: view.settings.accent = modelData.id
                        contentItem: Column {
                            spacing: 6
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 34
                                height: 34
                                radius: 17
                                color: "transparent"
                                border.width: 2
                                border.color: accentChip.chosen ? accentChip.swatch
                                              : accentChip.hovered ? Theme.hairline : "transparent"
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 24
                                    height: 24
                                    radius: 12
                                    color: accentChip.swatch
                                }
                            }
                            Label {
                                width: 64
                                horizontalAlignment: Text.AlignHCenter
                                text: accentChip.text
                                font.pixelSize: Theme.fontSmall
                                color: accentChip.chosen ? Theme.text : Theme.textMuted
                            }
                        }
                        background: null
                    }
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                spacing: 8
                Caption { text: qsTr("Language") }
                HxButton {
                    objectName: "settingsLanguageSystem"
                    text: qsTr("System")
                    checked: view.settings.language === ""
                    onClicked: view.settings.language = ""
                }
                HxButton {
                    objectName: "settingsLanguageEn"
                    text: "English"
                    checked: view.settings.language === "en"
                    onClicked: view.settings.language = "en"
                }
                HxButton {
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
            spacing: 12
            Heading { text: qsTr("Data") }
            Note {
                Layout.fillWidth: true
                font.pixelSize: Theme.fontSize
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
                font.pixelSize: Theme.fontSize
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
            }
            Item { Layout.fillHeight: true }
        }
    }
}
