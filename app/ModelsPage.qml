import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Modelos: el catálogo, con una pestaña para los de texto, otra
// para los de imagen y otra para los de video; cada modelo con sus versiones y su
// descarga.
SettingsPage {
    id: page
    objectName: "modelsPage"
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engineManager
    // Pide elegir los bajados de ese tipo en Motor y modelo.
    signal chooseRequested(string kind)

    // La pestaña de la biblioteca: «text» (modelos de chat), «image» o «video».
    property string libraryKind: "text"
    // El modelo del catálogo que está abierto (su id), o ninguno.
    property string openModel: ""
    // Lo que se busca en el catálogo: todas las palabras, en el nombre o en lo que
    // dice de sí, sin mayúsculas ni acentos.
    property string search: ""
    function plain(text) {
        return String(text).normalize("NFD").replace(/[̀-ͯ]/g, "").toLowerCase()
    }
    function matches(m) {
        const words = plain(search).split(/\s+/).filter(w => w !== "")
        const haystack = plain([m.name, m.family, m.aboutEn, m.aboutEs].join(" "))
        return words.every(w => haystack.includes(w))
    }
    readonly property var libraryCatalog: models.catalog.filter(m => m.kind === libraryKind && matches(m))
    // La dirección del catálogo va plegada: casi nadie la cambia.
    property bool advancedOpen: false
    readonly property bool spanish: Helpers.spanish(settings.language)

    // Lo que se dice de un modelo con la variante `v` elegida.
    function modelFacts(m, v) {
        let facts = []
        if (m.parameters !== "") facts.push(m.parameters)
        if (v.quantization !== "") facts.push(v.quantization)
        // Visión, herramientas y pensar van como iconos junto al nombre.
        if (m.kind === "image") facts.push(qsTr("creates images"))
        else if (m.kind === "video") facts.push(qsTr("creates videos"))
        else if (!m.vision) facts.push(qsTr("text only"))
        facts.push(Helpers.gigabytes(v.size))
        if (v.vramGb > 0) facts.push(qsTr("made for %1 GB of VRAM").arg(Helpers.number(v.vramGb)))
        if (v.memoryGb > 0) facts.push(qsTr("needs about %1 GB of memory").arg(Helpers.number(v.memoryGb)))
        if (v.minEngine !== "") facts.push(qsTr("engine %1 or later").arg(v.minEngine))
        return facts.join(" · ")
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
        const vram = Helpers.number(Math.round(models.vramGb * 10) / 10)
        if (!m.fits)
            return m.variants.length > 1
                ? qsTr("None of its versions fits in your graphics card (%1 GB): the smallest may run slowly or not load.").arg(vram)
                : qsTr("It does not fit in your graphics card (%1 GB): it may run slowly or not load.").arg(vram)
        if (m.variants.length < 2)
            return ""
        const best = m.variants.find(v => v.recommended)
        return qsTr("Recommended for your graphics card (%1 GB): %2.").arg(vram).arg(spanish ? best.nameEs : best.nameEn)
    }

    // La tarjeta gráfica: de ella sale la versión recomendada de cada modelo.
    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 14
        implicitHeight: gpuRow.implicitHeight + 24
        radius: 12
        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.08)
        border.width: 1
        border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
        RowLayout {
            id: gpuRow
            x: 16
            width: parent.width - 32
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            HxIcon { name: "cpu"; size: 16; tone: Theme.accent }
            Label {
                objectName: "gpuNote"
                Layout.fillWidth: true
                text: page.models.vramGb > 0
                    ? qsTr("Your graphics card: %1, %2 GB of VRAM. The catalog recommends the version of each model that fits.")
                      .arg(page.models.gpuName).arg(Helpers.number(Math.round(page.models.vramGb * 10) / 10))
                    : qsTr("The VRAM of your graphics card is not known: choose the version of each model yourself.")
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSettings
                color: Theme.textSoft
            }
        }
    }
    // Las pestañas, la búsqueda y Actualizar.
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 16
        spacing: 12
        // Texto, imagen o video: cada pestaña con sus modelos, descargas y variantes.
        SegmentBar {
            Segment {
                objectName: "libraryText"
                text: qsTr("Text")
                hint: qsTr("Models to chat with")
                checked: page.libraryKind === "text"
                onClicked: page.libraryKind = "text"
            }
            Segment {
                objectName: "libraryImage"
                text: qsTr("Image")
                hint: qsTr("Models that create images")
                checked: page.libraryKind === "image"
                onClicked: page.libraryKind = "image"
            }
            Segment {
                objectName: "libraryVideo"
                text: qsTr("Video")
                hint: qsTr("Models that create videos")
                checked: page.libraryKind === "video"
                onClicked: page.libraryKind = "video"
            }
        }
        SettingsField {
            objectName: "catalogSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Search the catalog")
            onTextChanged: page.search = text
        }
        SettingsButton {
            objectName: "refreshCatalog"
            kind: "quiet"
            text: qsTr("Refresh")
            enabled: page.models.catalogState !== "loading" && page.settings.catalogUrl !== ""
            onClicked: page.models.refreshCatalog()
        }
    }

    // El catálogo.
    SettingsGroup {
        Layout.topMargin: 6
        SettingRow {
            visible: description !== ""
            descriptionName: "catalogNote"
            descriptionColor: page.models.catalogState === "error" ? Theme.danger : Theme.textMuted
            description: page.settings.catalogUrl === "" ? qsTr("There is no published catalog yet.")
                : page.models.catalogState === "loading" ? qsTr("Getting the catalog…")
                : page.models.catalogState === "error" ? page.models.catalogError
                : page.models.catalogState === "ready" && page.libraryCatalog.length === 0 && page.search.trim() !== ""
                  ? qsTr("Nothing in the catalog matches “%1”.").arg(page.search.trim())
                : page.models.catalogState === "ready" && page.libraryCatalog.length === 0
                  ? (page.libraryKind === "image" ? qsTr("The catalog has no image models yet.")
                     : page.libraryKind === "video" ? qsTr("The catalog has no video models yet.") : qsTr("The catalog is empty."))
                : ""
        }
        Repeater {
            model: page.libraryCatalog
            // Una fila por modelo: el icono, el nombre con lo que sabe hacer,
            // una línea de qué es y, a la derecha, cómo está. Al pulsarla se
            // abre con sus versiones, los detalles y los botones.
            Item {
                id: card
                required property var modelData
                readonly property var m: modelData
                // La variante elegida: los botones y el progreso son de ella.
                readonly property var v: page.chosenVariant(m)
                readonly property bool busy: v.state === "downloading" || v.state === "verifying"
                // Lo bajado: mientras baja llega aparte del catálogo, para no rehacer las tarjetas.
                readonly property real got: Helpers.received(page.models.progress, v)
                readonly property bool open: page.openModel === m.id
                readonly property string about: page.spanish ? m.aboutEs : m.aboutEn
                // Para las pruebas, como en las demás filas.
                readonly property string title: m.name
                readonly property string description: page.modelFacts(m, v)
                objectName: "catalogModel"
                width: parent ? parent.width : 0
                implicitHeight: cardColumn.implicitHeight + 12

                Rectangle {
                    visible: !card.Positioner.isFirstItem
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
                    color: card.open ? Theme.surface : cardHover.hovered ? Theme.surface : "transparent"
                    opacity: card.open ? 1 : 0.7
                }
                ColumnLayout {
                    id: cardColumn
                    x: 20
                    y: 6
                    width: parent.width - 40
                    spacing: 0

                    // La cabecera: se pulsa para abrir o cerrar.
                    Item {
                        objectName: "catalogToggle"
                        Layout.fillWidth: true
                        implicitHeight: headRow.implicitHeight + 20
                        HoverHandler { id: cardHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: page.openModel = card.open ? "" : card.m.id }
                        Accessible.role: Accessible.Button
                        Accessible.name: card.m.name

                        RowLayout {
                            id: headRow
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            spacing: 14
                            ModelTile {
                                name: card.m.name
                                kind: card.m.kind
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
                                        font.pixelSize: Theme.fontSize + 1
                                        font.weight: Font.Medium
                                        color: Theme.text
                                    }
                                    Row {
                                        id: abilities
                                        spacing: 4
                                        AbilityIcon { objectName: "abilityVision"; visible: card.m.vision; icon: "eye"; tip: qsTr("Sees images") }
                                        AbilityIcon { objectName: "abilityTools"; visible: card.m.tools; icon: "wrench"; tip: qsTr("Uses tools") }
                                        AbilityIcon { objectName: "abilityThinking"; visible: card.m.thinking; icon: "brain"; tip: qsTr("Thinks before answering") }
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
                                    font.pixelSize: Theme.fontSettings
                                    color: Theme.textMuted
                                }
                            }
                            // Cómo está la versión elegida.
                            Label {
                                objectName: "catalogState"
                                text: card.busy ? Math.floor(100 * card.got / Math.max(1, card.v.size)) + " %"
                                    : card.v.state === "paused" ? qsTr("Paused")
                                    : card.v.state === "installed" ? qsTr("Downloaded")
                                    : Helpers.gigabytes(card.v.size)
                                font.pixelSize: Theme.fontSettings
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
                        SettingsNote {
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
                                        text: (page.spanish ? modelData.nameEs : modelData.nameEn)
                                              + " · " + Helpers.gigabytes(modelData.size)
                                              + (modelData.recommended ? " · " + qsTr("recommended") : "")
                                              + (modelData.state === "installed" ? " · " + qsTr("downloaded") : "")
                                        hint: modelData.recipe
                                        checked: modelData.key === card.v.key
                                        onClicked: page.chooseVariant(card.m, modelData.key)
                                    }
                                }
                            }
                        }
                        SettingsNote {
                            objectName: "catalogFit"
                            Layout.fillWidth: true
                            visible: text !== ""
                            color: card.m.fits ? Theme.textDim : Theme.danger
                            text: page.fitNote(card.m)
                        }
                        // Lo pide un motor más nuevo que el que hay: antes de bajarlo.
                        SettingsNote {
                            objectName: "catalogEngine"
                            Layout.fillWidth: true
                            visible: { page.engineManager.installedVersion; return card.v.minEngine !== "" && Helpers.samePath(page.settings.runtimePath, page.engineManager.installedRuntime)
                                              && page.engineManager.olderThan(card.v.minEngine) }
                            color: Theme.danger
                            text: qsTr("It needs engine %1 or later and yours is %2: update it in Settings › Updates.")
                                .arg(card.v.minEngine).arg(page.engineManager.installedVersion)
                        }
                        SettingsNote {
                            Layout.fillWidth: true
                            visible: card.v.recipe !== ""
                            text: qsTr("Converted with: %1").arg(card.v.recipe)
                        }
                        // El progreso de la descarga.
                        DownloadProgress {
                            visible: card.busy || card.v.state === "paused"
                            fraction: card.got / Math.max(1, card.v.size)
                        }
                        SettingsNote {
                            objectName: "catalogProgress"
                            Layout.fillWidth: true
                            visible: text !== ""
                            color: card.v.error !== "" ? Theme.danger : Theme.textDim
                            text: card.v.state === "verifying"
                                  ? qsTr("Checking what was already downloaded… %1 of %2").arg(Helpers.gigabytes(card.got)).arg(Helpers.gigabytes(card.v.size))
                                : card.v.state === "downloading"
                                  ? qsTr("Downloading… %1 of %2").arg(Helpers.gigabytes(card.got)).arg(Helpers.gigabytes(card.v.size))
                                : card.v.error !== "" ? card.v.error
                                : card.v.state === "paused"
                                  ? qsTr("Paused at %1 of %2.").arg(Helpers.gigabytes(card.got)).arg(Helpers.gigabytes(card.v.size))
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
                                enabled: page.models.folder !== ""
                                onClicked: card.busy ? page.models.pause(card.v.key) : page.models.download(card.v.key)
                            }
                            SettingsButton {
                                visible: card.v.state === "paused"
                                text: qsTr("Discard")
                                onClicked: page.models.discard(card.v.key)
                            }
                            // Bajado: se elige en Motor y modelo, no aquí.
                            SettingsButton {
                                objectName: "catalogChoose"
                                visible: card.v.state === "installed"
                                text: qsTr("Choose in Engine and model")
                                onClicked: {
                                    page.chooseRequested(card.m.kind)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // De dónde sale el catálogo, plegado.
    HxButton {
        objectName: "catalogAdvanced"
        Layout.topMargin: 10
        kind: "quiet"
        quietText: Theme.textMuted
        text: qsTr("Advanced: catalog address") + (page.advancedOpen ? "  ▴" : "  ▾")
        font.pixelSize: Theme.fontSettings
        onClicked: page.advancedOpen = !page.advancedOpen
    }
    SettingsGroup {
        visible: page.advancedOpen
        Layout.topMargin: 0
        SettingRow {
            title: qsTr("Catalog address")
            description: qsTr("A catalog.json with the models that can be downloaded.")
            SettingsButton {
                text: qsTr("Save")
                enabled: catalogField.text.trim() !== page.settings.catalogUrl
                onClicked: {
                    page.settings.catalogUrl = catalogField.text
                    page.models.refreshCatalog()
                }
            }
            below: SettingsField {
                id: catalogField
                objectName: "catalogUrl"
                Layout.fillWidth: true
                placeholderText: "https://huggingface.co/…/resolve/main/catalog.json"
                text: page.settings.catalogUrl
                onAccepted: page.settings.catalogUrl = text
            }
        }
    }
}
