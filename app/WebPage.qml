import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Web: si el modelo usa la web y con qué buscador, con su
// clave o su servidor.
SettingsPage {
    id: page
    required property AppSettings settings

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
        target: page.settings
        function onSearchChanged() {
            page.searchRevision++
        }
        function onSearchTested(engine, results, error) {
            page.testing = ""
            if (engine !== page.settings.searchEngine)
                return
            page.searchNoteBad = error !== ""
            page.searchNote = error !== "" ? error : qsTr("It works: the test search gave %1 results.").arg(results)
        }
    }

    SettingsNote {
        Layout.fillWidth: true
        leftPadding: 2
        text: qsTr("The model decides in each message whether it needs to search or read a page; what it searches goes to the search engine chosen here. DuckDuckGo needs nothing, the others need your key or your own server. Keys are kept in a separate file on this computer and are not shown again.")
    }
    SettingsGroup {
        title: qsTr("Web search")
        SettingRow {
            title: qsTr("Use the web")
            descriptionName: "settingsSearchActive"
            description: !page.settings.webAllowed
                         ? qsTr("The model does not use the web.")
                         : page.settings.activeSearchEngine === page.settings.searchEngine
                         ? qsTr("Searching now with %1.").arg(page.engineName(page.settings.activeSearchEngine))
                         : qsTr("Searching with DuckDuckGo until you save the %1 %2.")
                               .arg(page.engineName(page.settings.searchEngine))
                               .arg(page.settings.searchEngine === "searxng" ? qsTr("server address") : qsTr("key"))
            // El modelo busca cuando le hace falta, o nunca.
            SegmentBar {
                objectName: "settingsWebPill"
                Segment {
                    objectName: "settingsWebOn"
                    text: qsTr("Auto")
                    hint: qsTr("The model searches when it needs to")
                    checked: page.settings.webAllowed
                    onClicked: page.settings.webAllowed = true
                }
                Segment {
                    objectName: "settingsWebOff"
                    text: qsTr("Turned off")
                    hint: qsTr("The model never uses the web")
                    checked: !page.settings.webAllowed
                    onClicked: page.settings.webAllowed = false
                }
            }
        }
        SettingRow {
            title: qsTr("Search with")
            description: page.engine.about
            SegmentBar {
                Repeater {
                    model: page.engines
                    Segment {
                        required property var modelData
                        objectName: "settingsSearch_" + modelData.id
                        text: modelData.name
                        checked: page.settings.searchEngine === modelData.id
                        onClicked: {
                            page.searchNote = ""
                            page.settings.searchEngine = modelData.id
                        }
                    }
                }
            }
            below: SettingsButton {
                objectName: "settingsSearchSite"
                visible: page.engine.site !== ""
                kind: "quiet"
                padding: 3
                leftPadding: 8
                rightPadding: 8
                Layout.leftMargin: -8
                text: qsTr("Get a key at %1").arg(page.engine.site.replace("https://", "")) + "  ↗"
                hint: page.engine.site
                onClicked: Qt.openUrlExternally(page.engine.site)
            }
        }
        SettingRow {
            title: page.settings.searchEngine === "duckduckgo" ? "DuckDuckGo"
                 : page.settings.searchEngine === "searxng" ? qsTr("Server") : qsTr("Key")
            description: page.settings.searchEngine === "duckduckgo" ? qsTr("Make one real search to see that it works")
                       : ""
            // Lo guardado: cómo acaba la clave (o la dirección), probar y quitar.
            Label {
                objectName: "settingsSearchSaved"
                visible: page.saved
                text: page.settings.searchCredentialHint(page.settings.searchEngine) + page.credentialTick
                font.pixelSize: Theme.fontSettings
                color: Theme.text
                elide: Text.ElideMiddle
                Layout.maximumWidth: 300
            }
            SettingsField {
                id: credentialField
                objectName: "settingsSearchCredential"
                visible: page.settings.searchEngine !== "duckduckgo" && !page.saved
                Layout.preferredWidth: Math.min(320, page.columnWidth * 0.4)
                echoMode: page.settings.searchEngine === "searxng" ? TextInput.Normal : TextInput.Password
                placeholderText: page.engine.placeholder
                onAccepted: page.saveCredential()
            }
            SettingsButton {
                objectName: "settingsSearchSave"
                visible: credentialField.visible
                enabled: credentialField.text.trim() !== ""
                text: qsTr("Save")
                onClicked: page.saveCredential()
            }
            SettingsButton {
                objectName: "settingsSearchTest"
                visible: page.saved || page.settings.searchEngine === "duckduckgo"
                enabled: page.testing === ""
                text: page.testing === "" ? qsTr("Test") : qsTr("Testing…")
                hint: qsTr("Make one real search to see that it works")
                onClicked: {
                    page.searchNote = ""
                    page.testing = page.settings.searchEngine
                    page.settings.testSearch(page.settings.searchEngine)
                }
            }
            SettingsButton {
                objectName: "settingsSearchRemove"
                visible: page.saved
                kind: "quiet"
                text: qsTr("Remove")
                onClicked: {
                    page.searchNote = ""
                    page.settings.setSearchCredential(page.settings.searchEngine, "")
                }
            }
            below: SettingsNote {
                objectName: "settingsSearchNote"
                visible: page.searchNote !== ""
                Layout.fillWidth: true
                color: page.searchNoteBad ? Theme.danger : Theme.textMuted
                text: page.searchNote
            }
        }
    }
}
