import QtCore
import QtQuick
import QtQuick.Effects
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Shapes
import HexCore.Backend

// La ventana: una barra lateral y, a su derecha, la conversación o los ajustes.
// Con los ajustes abiertos la barra lateral pasa a ser su menú de secciones.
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
        // La misma regla que `spanish` en SettingsView.qml.
        const spanish = settings.language === "es"
                        || (settings.language === "" && Qt.locale().name.startsWith("es"))
        for (const m of models.catalog)
            for (const v of m.variants)
                if (v.file.toLowerCase() === file.toLowerCase()) {
                    const variant = m.variants.length > 1 ? (spanish ? v.nameEs : v.nameEn) : ""
                    return variant === "" ? m.name : m.name + " · " + variant
                }
        return file.replace(/\.hnf$/i, "")
    }
    required property EngineManager engines
    required property AppUpdater updater
    // La memoria entre conversaciones; null si no se pudo abrir memory.db.
    property MemoryService memory: null
    // Por qué no se guardan las conversaciones, si no se pudo abrir el fichero.
    required property string storageError
    // Las imágenes que acompañarán al mensaje siguiente (URL), en su orden.
    property var attachedImages: []
    property var attachedDocuments: []
    // Buscar en la web antes de contestar. No se recuerda entre arranques.
    // Cómo acabó la descarga de cada dirección pedida en esta sesión; se
    // enseña debajo de lo que se descargó.
    property var downloadNotes: ({})
    // Dónde se guardó cada archivo descargado en esta sesión, por su dirección.
    property var savedFiles: ({})
    // Lo que no se abre con un clic porque se ejecutaría: de esos se abre la carpeta.
    readonly property var runnableSuffixes: ["exe", "msi", "bat", "cmd", "com", "scr", "ps1", "vbs", "js",
        "jse", "wsf", "hta", "lnk", "jar", "appimage", "sh", "deb", "rpm", "apk", "dmg", "pkg", "reg"]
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
        { group: qsTr("Model"), name: qsTr("Engine and model"), icon: "cpu", page: 0, ready: true },
        { group: qsTr("Model"), name: qsTr("Models"), icon: "boxes", page: 1, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Conversation"), icon: "message-square", page: 2, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Personality"), icon: "user", page: 9, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Memory"), icon: "bookmark", page: 10, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Web"), icon: "globe", page: 3, ready: true },
        { group: qsTr("Assistant"), name: qsTr("Tools"), icon: "wrench", page: 7, ready: false },
        { group: qsTr("Application"), name: qsTr("Interface"), icon: "palette", page: 4, ready: true },
        { group: qsTr("Application"), name: qsTr("Data"), icon: "database", page: 5, ready: true },
        { group: qsTr("Application"), name: qsTr("Updates"), icon: "refresh-cw", page: 6, ready: true },
        { group: qsTr("Devices"), name: qsTr("External access"), icon: "smartphone", page: 8, ready: false }
    ]
    // Un número de tokens corto: 812, 12,8k.
    function tokenCount(n) {
        return n < 1000 ? String(n) : (n / 1000).toLocaleString(Qt.locale(), "f", 1) + "k"
    }
    readonly property string settingsTitle: {
        const found = sections.find(s => s.page === settingsSection)
        return found ? found.name : ""
    }

    width: 1040
    height: 680
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    title: "Hex-core " + Qt.application.version
    color: Theme.window
    // La barra de título de Windows, con los colores del tema y no con el acento del sistema.
    readonly property var frameColors: [Theme.window, Theme.textSoft, Theme.light]
    function paintFrame() {
        TitleBar.paint(window, Theme.window, Theme.textSoft, !Theme.light)
    }
    onFrameColorsChanged: paintFrame()
    Component.onCompleted: paintFrame()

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
    readonly property bool anyUpdate: updater.updateAvailable || engineUpdate
    function updateText() {
        if (updater.updateAvailable && engineUpdate)
            return qsTr("New versions: Hex %1 and the Héctor engine %2")
                .arg(updater.available.version || "").arg(engines.available.version || "")
        if (updater.updateAvailable)
            return qsTr("New version of Hex: %1").arg(updater.available.version || "")
        return qsTr("New version of the Héctor engine: %1").arg(engines.available.version || "")
    }

    // «Búsqueda web ×2 · Página leída ×3 · Imagen creada · 14 s»
    function toolsUsedText(tools) {
        const names = {
            "web_search": qsTr("Web search"),
            "web_read": qsTr("Page read"),
            "web_download": qsTr("File offered"),
            "create_document": qsTr("Document created"),
            "create_image": qsTr("Image created")
        }
        let parts = []
        let ms = 0
        for (const tool of tools) {
            let part = names[tool.name] || tool.name
            if (tool.count > 1)
                part += " ×" + tool.count
            if (tool.failed > 0)
                part += " (" + (tool.failed === tool.count ? qsTr("failed") : qsTr("%1 failed").arg(tool.failed)) + ")"
            parts.push(part)
            ms += tool.ms
        }
        if (ms >= 100)
            parts.push(ms < 10000 ? Number(ms / 1000).toLocaleString(Qt.locale(), "f", 1) + " s"
                                  : ms < 60000 ? Math.round(ms / 1000) + " s"
                                               : Math.floor(ms / 60000) + " min " + Math.round(ms % 60000 / 1000) + " s")
        return parts.join("  ·  ")
    }

    function statusText() {
        if (!settings.configured)
            return qsTr("No engine or model chosen. Open Settings.")
        switch (chat.state) {
        case ChatSession.Loading: return qsTr("Loading the model…")
        case ChatSession.Ready:
            return chat.asleep ? qsTr("Released to free memory; your next message loads it again.") : qsTr("Ready")
        case ChatSession.Generating: return qsTr("Answering…")
        case ChatSession.Failed: return qsTr("Error: %1").arg(chat.error)
        }
        return ""
    }

    // Cuánto se deja pensar al modelo, de nada a todo: el índice es el nivel.
    readonly property var thinkingLevels: [qsTr("Off"), qsTr("Light"), qsTr("Moderate"), qsTr("Extreme")]
    // Lo mismo, para elegir: cada nivel con lo que supone.
    readonly property var thinkingChoices: [
        { name: qsTr("Without thinking"), detail: qsTr("Answers straight away.") },
        { name: capitalized(thinkingLevels[1]), detail: qsTr("Reasons a little before answering.") },
        { name: capitalized(thinkingLevels[2]), detail: qsTr("Reasons calmly; takes a while longer.") },
        { name: capitalized(thinkingLevels[3]), detail: qsTr("Reasons in depth, for hard problems; takes much longer.") }
    ]

    function capitalized(text) {
        return text.charAt(0).toUpperCase() + text.slice(1)
    }

    function noteText(note) {
        switch (note) {
        case "": return ""
        case "cancelled": return qsTr("Stopped.")
        case "max_tokens": return qsTr("Cut off: it reached the answer length limit.")
        case "context_full": return qsTr("Cut off: the context is full.")
        }
        return qsTr("Error: %1").arg(note)
    }

    function submit() {
        if (chat.state !== ChatSession.Ready
                || (input.text.trim() === "" && attachedImages.length === 0 && attachedDocuments.length === 0))
            return
        chat.send(input.text, attachedImages, attachedDocuments, settings.webAllowed && chat.webAvailable)
        input.clear()
        attachedImages = []
        attachedDocuments = []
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

    // Guardar una fuente: la persona elige dónde.
    // `name`, si se sabe, es el nombre que propone el diálogo; si no, el de la dirección.
    function askToSave(url, name) {
        saveDialog.sourceUrl = url
        saveDialog.document = null
        saveDialog.image = false
        saveDialog.currentFolder = StandardPaths.writableLocation(StandardPaths.DownloadLocation)
        saveDialog.selectedFile = saveDialog.currentFolder + "/"
                + encodeURIComponent((name || fileName(url.split("?")[0])).replace(/[\\/:*?"<>|]/g, "_"))
        saveDialog.open()
    }

    // Un documento que creó el modelo: se escribe donde elija la persona (en
    // Documentos, de entrada).
    function askToSaveDocument(file) {
        saveDialog.sourceUrl = file.url
        saveDialog.document = file
        saveDialog.image = false
        saveDialog.currentFolder = StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        saveDialog.selectedFile = saveDialog.currentFolder + "/" + encodeURIComponent(file.name)
        saveDialog.open()
    }

    // Una imagen que creó el modelo: se copia donde elija la persona (en
    // Imágenes, de entrada).
    // La imagen, en grande, sin salir del chat.
    function showImage(picture) {
        imageViewer.image = picture
        imageViewer.open()
    }

    function askToSaveImage(picture) {
        saveDialog.sourceUrl = picture.url
        saveDialog.document = null
        saveDialog.image = true
        saveDialog.currentFolder = StandardPaths.writableLocation(StandardPaths.PicturesLocation)
        saveDialog.selectedFile = saveDialog.currentFolder + "/" + encodeURIComponent(qsTr("image") + "-" + picture.seed + ".png")
        saveDialog.open()
    }

    // Verlo sin guardarlo: se escribe en una carpeta temporal y se abre con el
    // programa que tenga el equipo.
    function viewDocument(file) {
        const path = chat.previewDocument(file)
        if (path !== "") {
            Qt.openUrlExternally(localFile(path))
            return
        }
        const notes = Object.assign({}, window.downloadNotes)
        notes[file.url] = qsTr("Could not open the document")
        window.downloadNotes = notes
    }

    // Guardar un bloque de código: la persona elige dónde; se propone un nombre
    // con la extensión de su lenguaje.
    function askToSaveCode(block) {
        codeSaveDialog.block = block
        codeSaveDialog.code = block.piece.text
        codeSaveDialog.selectedFile = codeSaveDialog.currentFolder + "/code." + Markdown.suffix(block.piece.language || "")
        codeSaveDialog.open()
    }

    // La dirección `file:` de una ruta del equipo.
    function localFile(path) {
        const slashed = path.replace(/\\/g, "/")
        const encoded = slashed.split("/").map(encodeURIComponent).join("/").replace(/^([A-Za-z])%3A/, "$1:")
        return "file://" + (slashed.startsWith("/") ? "" : "/") + encoded
    }

    // Un tamaño en bytes para la persona; vacío si no se sabe.
    function sizeText(bytes) {
        if (bytes === undefined || bytes < 0)
            return ""
        if (bytes < 1024)
            return qsTr("%1 bytes").arg(bytes)
        if (bytes < 1024 * 1024)
            return qsTr("%1 KB").arg(Math.round(bytes / 1024))
        if (bytes < 1024 * 1024 * 1024)
            return qsTr("%1 MB").arg(Number(bytes / (1024 * 1024)).toLocaleString(Qt.locale(), "f", 1))
        return qsTr("%1 GB").arg(Number(bytes / (1024 * 1024 * 1024)).toLocaleString(Qt.locale(), "f", 1))
    }

    Connections {
        target: chat
        function onSourceSaved(url, path, error) {
            if (error === "") {
                const saved = Object.assign({}, window.savedFiles)
                saved[url] = path
                window.savedFiles = saved
            }
            const notes = Object.assign({}, window.downloadNotes)
            notes[url] = error === "" ? qsTr("Saved to %1").arg(path)
                       : url.startsWith("document:") || url.startsWith("file:") ? qsTr("Could not save: %1").arg(error)
                       : qsTr("Could not download: %1").arg(error)
            window.downloadNotes = notes
        }
    }

    function fileName(url) {
        return decodeURIComponent(url.split("/").pop())
    }

    function detach(index) {
        const images = []
        for (let i = 0; i < attachedImages.length; ++i)
            if (i !== index)
                images.push(attachedImages[i])
        attachedImages = images
    }

    // Una tarjeta flotante para elegir, encima de la caja de escritura.
    // Arriba del todo, en el chat y en Ajustes: hay una versión nueva de Hex.
    // Hex la busca solo al arrancar; «Ver» lleva a Ajustes › Actualizaciones.
    component UpdateBanner: Rectangle {
        objectName: "updateBanner"
        visible: window.anyUpdate && !window.updateBannerClosed
        Layout.fillWidth: true
        implicitHeight: visible ? 40 : 0
        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.light ? 0.14 : 0.12)
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 10
            spacing: 10
            HxIcon {
                name: "refresh-cw"
                tone: Theme.accent
            }
            Label {
                objectName: "updateBannerText"
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: window.updateText()
                color: Theme.text
                font.pixelSize: Theme.fontSmall + 1
            }
            HxButton {
                objectName: "updateBannerShow"
                visible: !(window.showSettings && window.settingsSection === 6)
                kind: "accent"
                text: qsTr("See the update")
                font.pixelSize: Theme.fontSmall
                padding: 5
                leftPadding: 12
                rightPadding: 12
                onClicked: {
                    window.settingsSection = 6
                    window.showSettings = true
                }
            }
            HxButton {
                objectName: "updateBannerClose"
                kind: "quiet"
                text: "✕"
                font.pixelSize: Theme.fontSmall
                padding: 5
                leftPadding: 10
                rightPadding: 10
                Accessible.name: qsTr("Close")
                ToolTip.text: qsTr("Hide until the next start")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                onClicked: window.updateBannerClosed = true
            }
        }
    }

    component PopupCard: Popup {
        padding: 6
        margins: 8
        background: Rectangle {
            color: Theme.surface
            radius: 12
            border.width: 1
            border.color: Theme.surfaceHover
        }
    }

    // Una opción de esas tarjetas: el nombre, debajo lo que supone y, si es la
    // elegida, la marca.
    component ChoiceRow: AbstractButton {
        id: row
        property string detail: ""
        property bool chosen: false
        implicitWidth: 300
        implicitHeight: rowContent.implicitHeight + 14
        Accessible.name: text
        background: Rectangle {
            radius: 8
            color: row.hovered && row.enabled ? Theme.surfaceHover : "transparent"
        }
        contentItem: Item {
            RowLayout {
                id: rowContent
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: row.text
                        font.pixelSize: Theme.fontSize
                        color: !row.enabled ? Theme.textDim : row.chosen ? Theme.accent : Theme.text
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: row.detail !== ""
                        text: row.detail
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textDim
                        wrapMode: Text.Wrap
                    }
                }
                Label {
                    visible: row.chosen
                    text: "✓"
                    font.pixelSize: Theme.fontSize
                    color: Theme.accent
                }
            }
        }
    }

    // El dibujo de pensar: un cerebro visto desde arriba, dos mitades festoneadas.
    component BrainIcon: Item {
        id: brain
        property color tone: Theme.textMuted
        width: 18
        height: 18
        Shape {
            width: 24
            height: 24
            scale: brain.width / 24
            transformOrigin: Item.TopLeft
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: brain.tone
                strokeWidth: 2
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg {
                    path: "M12 4 A2.9 2.9 0 0 0 7.3 5.5 A2.9 2.9 0 0 0 4.4 9.5 A2.9 2.9 0 0 0 4.4 14.5"
                          + " A2.9 2.9 0 0 0 7.3 18.5 A2.9 2.9 0 0 0 12 20"
                          + " A2.9 2.9 0 0 0 16.7 18.5 A2.9 2.9 0 0 0 19.6 14.5 A2.9 2.9 0 0 0 19.6 9.5"
                          + " A2.9 2.9 0 0 0 16.7 5.5 A2.9 2.9 0 0 0 12 4 V20"
                          + " M9.9 9.2 L12 10.8 L14.1 9.2 M9.9 14.2 L12 15.8 L14.1 14.2"
                }
            }
        }
    }

    // El dibujo de la búsqueda en la web: un globo.
    component WebIcon: Shape {
        id: globe
        property color tone: Theme.textMuted
        width: 14
        height: 14
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: globe.tone
            strokeWidth: 1.2
            fillColor: "transparent"
            PathAngleArc { centerX: 7; centerY: 7; radiusX: 6; radiusY: 6; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: globe.tone
            strokeWidth: 1.2
            fillColor: "transparent"
            PathAngleArc { centerX: 7; centerY: 7; radiusX: 2.6; radiusY: 6; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: globe.tone
            strokeWidth: 1.2
            fillColor: "transparent"
            startX: 1
            startY: 7
            PathLine { x: 13; y: 7 }
        }
    }

    // Un engranaje de ocho dientes con su agujero: los ajustes.
    component GearIcon: Shape {
        id: gear
        property color tone: Theme.textSoft
        width: 16
        height: 16
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: gear.tone
            strokeWidth: 1.3
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            PathPolyline {
                path: {
                    const teeth = 8, outer = 7.3, inner = 5.4, c = 8
                    const step = 2 * Math.PI / teeth
                    // Cada diente: sube, va por fuera y baja; entre dientes, por dentro.
                    const angles = [[-0.30, inner], [-0.17, outer], [0.17, outer], [0.30, inner]]
                    let points = []
                    for (let i = 0; i < teeth; ++i)
                        for (const [f, r] of angles) {
                            const a = (i + f) * step
                            points.push(Qt.point(c + r * Math.cos(a), c + r * Math.sin(a)))
                        }
                    points.push(points[0])
                    return points
                }
            }
        }
        ShapePath {
            strokeColor: gear.tone
            strokeWidth: 1.3
            fillColor: "transparent"
            PathAngleArc { centerX: 8; centerY: 8; radiusX: 2.3; radiusY: 2.3; startAngle: 0; sweepAngle: 360 }
        }
    }

    // Una hoja con la esquina doblada y unas líneas de texto: el modelo está
    // con un documento.
    component DocumentIcon: Shape {
        id: page
        property color tone: Theme.textMuted
        width: 14
        height: 14
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: page.tone
            strokeWidth: 1.2
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            startX: 2.5
            startY: 1
            PathLine { x: 8.5; y: 1 }
            PathLine { x: 11.5; y: 4 }
            PathLine { x: 11.5; y: 13 }
            PathLine { x: 2.5; y: 13 }
            PathLine { x: 2.5; y: 1 }
        }
        ShapePath {
            strokeColor: page.tone
            strokeWidth: 1.2
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            startX: 8.5
            startY: 1
            PathLine { x: 8.5; y: 4 }
            PathLine { x: 11.5; y: 4 }
        }
        ShapePath {
            strokeColor: page.tone
            strokeWidth: 1.1
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            startX: 4.6
            startY: 7
            PathLine { x: 9.4; y: 7 }
            PathMove { x: 4.6; y: 9.3 }
            PathLine { x: 9.4; y: 9.3 }
            PathMove { x: 4.6; y: 11.4 }
            PathLine { x: 7.6; y: 11.4 }
        }
    }

    // Un documento adjunto: su tipo, su nombre y, si no cupo entero, que se recortó.
    component DocumentChip: Rectangle {
        id: chip
        property string name
        property bool truncated: false
        property bool removable: false
        signal removed()
        readonly property string kind: {
            const dot = name.lastIndexOf(".")
            return dot > 0 && name.length - dot <= 6 ? name.substring(dot + 1).toUpperCase() : "TXT"
        }
        implicitWidth: chipRow.implicitWidth + (removable ? 12 : 22)
        implicitHeight: 36
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.hairline
        Row {
            id: chipRow
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: kindLabel.implicitWidth + 10
                height: 20
                radius: 4
                color: Theme.surfaceHover
                Label {
                    id: kindLabel
                    anchors.centerIn: parent
                    text: chip.kind
                    font.pixelSize: 10
                    font.bold: true
                    color: Theme.accent
                }
            }
            Label {
                objectName: "documentName"
                anchors.verticalCenter: parent.verticalCenter
                text: chip.name
                elide: Text.ElideMiddle
                font.pixelSize: Theme.fontSmall
                color: Theme.textSoft
                width: Math.min(implicitWidth, 240)
            }
            Label {
                objectName: "documentTruncated"
                anchors.verticalCenter: parent.verticalCenter
                visible: chip.truncated
                text: qsTr("trimmed to fit")
                font.pixelSize: Theme.fontSmall
                color: Theme.textDim
            }
            HxButton {
                objectName: "removeDocument"
                anchors.verticalCenter: parent.verticalCenter
                visible: chip.removable
                kind: "quiet"
                text: "✕"
                font.pixelSize: Theme.fontSmall
                padding: 4
                leftPadding: 6
                rightPadding: 6
                hint: qsTr("Remove document")
                onClicked: chip.removed()
            }
        }
    }

    // Un archivo de la web que el modelo le ofrece a la persona: qué es, cuánto
    // ocupa y de dónde viene, y el botón para guardarlo. No se baja hasta que
    // ella lo pulsa y elige dónde.
    FontMetrics {
        id: codeMetrics
        font.family: Qt.platform.os === "windows" ? "Consolas" : "DejaVu Sans Mono"
        font.pixelSize: 14
    }

    // Un trozo de texto de la respuesta.
    Component {
        id: textPiece
        TextEdit {
            objectName: "modelMessage"
            readonly property var piece: parent ? parent.piece : ({})
            text: piece.html || ""
            wrapMode: TextEdit.Wrap
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.RichText
            font.pixelSize: 15
            color: Theme.text
            selectionColor: Theme.accent
            selectedTextColor: Theme.accentText
            // Un enlace del modelo se abre en el navegador. Solo los de la web y
            // el correo: nada que abra ficheros o programas del equipo.
            onLinkActivated: link => {
                if (/^(https?|mailto):/i.test(link))
                    Qt.openUrlExternally(link)
            }
            HoverHandler {
                cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor
            }
            ToolTip.text: hoveredLink
            ToolTip.visible: hoveredLink !== ""
            ToolTip.delay: 600
        }
    }

    // Un bloque de código de la respuesta: en un recuadro algo más hondo que la
    // ventana, sin borde, con sus colores, el lenguaje y para copiarlo o guardarlo.
    Component {
        id: codePiece
        Rectangle {
            id: block
            objectName: "codeBlock"
            readonly property var piece: parent ? parent.piece : ({})
            property string note: ""
            color: Theme.codeBackground
            radius: Theme.radius
            // Tan ancho como su línea más larga, sin pasar de la columna; nunca
            // tan estrecho que no quepa la cabecera.
            implicitWidth: Math.min(parent ? parent.maxWidth : 0,
                                    Math.max(400, Math.ceil(codeMetrics.advanceWidth("0") * (piece.columns || 0)) + 34))
            implicitHeight: blockColumn.implicitHeight

            Timer {
                id: noteTimer
                interval: 2500
                onTriggered: block.note = ""
            }
            function say(text) {
                note = text
                noteTimer.restart()
            }

            Column {
                id: blockColumn
                width: parent.width
                Item {
                    width: parent.width
                    height: 34
                    Label {
                        objectName: "codeLanguage"
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: block.piece.language || ""
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textDim
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Label {
                            objectName: "codeNote"
                            visible: block.note !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            rightPadding: 6
                            text: block.note
                            font.pixelSize: Theme.fontSmall
                            color: Theme.textMuted
                            elide: Text.ElideMiddle
                            width: Math.min(implicitWidth, block.width - 220)
                        }
                        HxButton {
                            objectName: "copyCode"
                            kind: "quiet"
                            padding: 3
                            leftPadding: 8
                            rightPadding: 8
                            font.pixelSize: Theme.fontSmall
                            text: qsTr("Copy")
                            hint: qsTr("Copy this code")
                            onClicked: {
                                Markdown.copy(block.piece.text)
                                block.say(qsTr("Copied"))
                            }
                        }
                        HxButton {
                            objectName: "saveCode"
                            kind: "quiet"
                            padding: 3
                            leftPadding: 8
                            rightPadding: 8
                            font.pixelSize: Theme.fontSmall
                            text: qsTr("Save…")
                            hint: qsTr("Save this code to a file")
                            onClicked: window.askToSaveCode(block)
                        }
                    }
                }
                TextEdit {
                    objectName: "codeText"
                    width: parent.width
                    leftPadding: 14
                    rightPadding: 14
                    bottomPadding: 12
                    text: block.piece.html || ""
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.RichText
                    font: codeMetrics.font
                    color: Theme.text
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                }
            }
        }
    }

    component FileCard: Rectangle {
        id: card
        property var file: ({})
        readonly property string kind: {
            const name = file.name || ""
            const dot = name.lastIndexOf(".")
            return dot > 0 && name.length - dot <= 10 ? name.substring(dot + 1).toUpperCase() : qsTr("FILE")
        }
        implicitWidth: Math.min(cardRow.implicitWidth + 20, 560)
        implicitHeight: 52
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.hairline
        Row {
            id: cardRow
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(fileKind.implicitWidth + 10, 34)
                height: 24
                radius: 4
                color: Theme.surfaceHover
                Label {
                    id: fileKind
                    anchors.centerIn: parent
                    text: card.kind
                    font.pixelSize: 10
                    font.bold: true
                    color: Theme.accent
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Label {
                    objectName: "fileName"
                    text: card.file.name || ""
                    elide: Text.ElideMiddle
                    width: Math.min(implicitWidth, 340)
                    font.pixelSize: Theme.fontSmall
                    color: Theme.text
                }
                Label {
                    objectName: "fileDetails"
                    text: card.file.document ? qsTr("Written by the model")
                                             : [window.sizeText(card.file.size), card.file.host].filter(part => part).join("  ·  ")
                    font.pixelSize: 11
                    color: Theme.textDim
                }
            }
            // Un documento creado: verlo, o guardarlo donde se quiera.
            HxButton {
                objectName: "viewDocument"
                visible: card.file.document === true
                anchors.verticalCenter: parent.verticalCenter
                kind: "quiet"
                text: qsTr("View")
                font.pixelSize: Theme.fontSmall
                padding: 5
                leftPadding: 12
                rightPadding: 12
                hint: qsTr("Open it with the program this computer uses for this kind of file")
                onClicked: window.viewDocument(card.file)
            }
            HxButton {
                objectName: "saveFile"
                anchors.verticalCenter: parent.verticalCenter
                text: card.file.document ? qsTr("Save…") : qsTr("Download…")
                font.pixelSize: Theme.fontSmall
                padding: 5
                leftPadding: 12
                rightPadding: 12
                hint: card.file.document ? qsTr("Save the document where you choose")
                                         : qsTr("Download this file from %1 and save it where you choose").arg(card.file.host)
                onClicked: card.file.document ? window.askToSaveDocument(card.file)
                                              : window.askToSave(card.file.url, card.file.name)
            }
            // Ya descargado: se abre con el programa que tenga el equipo para
            // ese tipo; lo que se ejecutaría, no: se abre su carpeta.
            HxButton {
                objectName: "openFile"
                readonly property string path: window.savedFiles[card.file.url] || ""
                readonly property bool runnable: window.runnableSuffixes.indexOf(
                    path.substring(path.lastIndexOf(".") + 1).toLowerCase()) >= 0
                anchors.verticalCenter: parent.verticalCenter
                visible: path !== ""
                kind: "quiet"
                text: runnable ? qsTr("Open folder") : qsTr("Open")
                font.pixelSize: Theme.fontSmall
                padding: 5
                leftPadding: 12
                rightPadding: 12
                hint: path
                onClicked: Qt.openUrlExternally(window.localFile(runnable ? path.substring(0, Math.max(path.lastIndexOf("/"), path.lastIndexOf("\\"))) : path))
            }
        }
    }

    // El dibujo del botón que pliega y despliega la barra: una ventana con su
    // barra a la izquierda.
    // Un botón redondo con un icono blanco, sobre una imagen.
    component PictureButton: Rectangle {
        id: action
        property string icon: ""
        property string hint: ""
        property bool active: false
        signal clicked()
        width: 30
        height: 30
        radius: 15
        color: area.containsMouse || active ? Qt.rgba(1, 1, 1, 0.2) : "transparent"
        Accessible.role: Accessible.Button
        Accessible.name: hint
        HxIcon {
            anchors.centerIn: parent
            name: action.icon
            size: 16
            tone: "white"
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: action.clicked()
        }
        ToolTip.visible: area.containsMouse && hint !== ""
        ToolTip.text: hint
        ToolTip.delay: 400
    }

    component SidebarButton: HxButton {
        id: toggle
        kind: "quiet"
        padding: 7
        leftPadding: 8
        rightPadding: 8
        contentItem: Item {
            implicitWidth: 18
            implicitHeight: 18
            Rectangle {
                anchors.centerIn: parent
                width: 18
                height: 14
                radius: 3.5
                color: "transparent"
                border.width: 1.5
                border.color: toggle.hovered ? Theme.text : Theme.textSoft
                Rectangle {
                    x: 4.5
                    y: 3.5
                    width: 1.5
                    height: 7
                    radius: 1
                    color: parent.border.color
                }
            }
        }
    }

    FileDialog {
        id: saveDialog
        property string sourceUrl
        property var document: null
        property bool image: false
        title: image ? qsTr("Save the image") : document ? qsTr("Save the document") : qsTr("Save the file")
        fileMode: FileDialog.SaveFile
        currentFolder: StandardPaths.writableLocation(StandardPaths.DownloadLocation)
        onAccepted: image ? chat.saveImage(sourceUrl, selectedFile)
                    : document ? chat.saveDocument(document, selectedFile) : chat.saveSource(sourceUrl, selectedFile)
    }

    FileDialog {
        id: codeSaveDialog
        property var block: null
        property string code
        title: qsTr("Save the code")
        fileMode: FileDialog.SaveFile
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: {
            const error = Markdown.saveText(selectedFile, code)
            const path = decodeURIComponent(selectedFile.toString().replace(/^file:\/{2,3}/, ""))
            if (block)
                block.say(error === "" ? qsTr("Saved to %1").arg(path) : qsTr("Could not save: %1").arg(error))
        }
    }

    FileDialog {
        id: imageDialog
        title: qsTr("Choose files")
        fileMode: FileDialog.OpenFiles
        nameFilters: (chat.vision ? [qsTr("Images") + " (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"] : [])
            .concat([qsTr("Documents") + " (*.pdf *.txt *.md *.csv *.json *.log)", qsTr("All files") + " (*)"])
        onAccepted: window.attach(selectedFiles)
    }

    Dialog {
        id: confirmDelete
        objectName: "confirmDelete"
        property var target: 0
        property string targetTitle: ""
        title: qsTr("Delete conversation")
        modal: true
        anchors.centerIn: parent
        width: Math.min(420, window.width - 48)

        Label {
            width: confirmDelete.availableWidth
            text: qsTr("Delete “%1”? This cannot be undone.").arg(confirmDelete.targetTitle)
            wrapMode: Text.Wrap
        }

        footer: DialogButtonBox {
            HxButton {
                objectName: "confirmDeleteButton"
                text: qsTr("Delete")
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                onClicked: {
                    chat.deleteConversation(confirmDelete.target)
                    confirmDelete.close()
                }
            }
            HxButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: confirmDelete.close()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- Barra lateral ----
        Rectangle {
            objectName: "sidebar"
            // Con los ajustes abiertos es su menú: entonces siempre está.
            visible: window.sidebarOpen || window.showSettings
            Layout.preferredWidth: Theme.sidebarWidth
            Layout.fillHeight: true
            color: Theme.sidebar

            // Con la conversación: las conversaciones guardadas.
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                // El botón de plegar, a la altura de la cabecera de la conversación.
                anchors.topMargin: 0
                spacing: 4
                visible: !window.showSettings

                RowLayout {
                    spacing: 4
                    SidebarButton {
                        objectName: "closeSidebar"
                        hint: qsTr("Hide the sidebar")
                        onClicked: window.sidebarOpen = false
                    }
                    // El nombre del modo; más adelante será un desplegable
                    // (código, vídeo…). Es un nombre propio: no se traduce.
                    Label {
                        objectName: "modeTitle"
                        text: "HexChat"
                        font.pixelSize: 16
                        font.weight: Font.Bold
                        color: Theme.text
                        leftPadding: 2
                        Layout.fillWidth: true
                    }
                }

                // Conversación nueva: una fila con su icono, como la de Ajustes.
                HxButton {
                    id: newConversationRow
                    objectName: "newConversation"
                    kind: "quiet"
                    align: Text.AlignLeft
                    text: qsTr("New conversation")
                    quietText: Theme.text
                    leftPadding: 11 + 16 + 9
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    enabled: chat.state === ChatSession.Ready
                    onClicked: chat.newConversation()
                    HxIcon {
                        x: 11
                        anchors.verticalCenter: parent.verticalCenter
                        name: "plus"
                        tone: newConversationRow.enabled ? Theme.text : Theme.textDim
                    }
                }

                Label {
                    visible: chat.persistent
                    text: qsTr("Conversations")
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textMuted
                    leftPadding: 6
                    topPadding: 10
                    bottomPadding: 2
                }
                HxField {
                    id: search
                    objectName: "conversationSearch"
                    visible: chat.persistent && (saved.count > 0 || text !== "")
                    placeholderText: qsTr("Search conversations")
                    font.pixelSize: Theme.fontSmall
                    padding: 5
                    Layout.fillWidth: true
                    Layout.bottomMargin: 4
                    onTextChanged: chat.conversationFilter = text
                    Keys.onEscapePressed: text = ""
                }
                Label {
                    visible: chat.persistent && saved.count === 0
                    text: search.text !== "" ? qsTr("Nothing found.") : qsTr("No saved conversations yet.")
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textDim
                    leftPadding: 6
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                ListView {
                    id: saved
                    objectName: "conversations"
                    visible: chat.persistent
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: chat.conversations
                    ScrollBar.vertical: ScrollBar {}

                    delegate: ItemDelegate {
                        id: row
                        objectName: "conversationRow"
                        required property var conversationId
                        required property string title
                        required property string snippet
                        // Con el título a la vista para cambiarlo.
                        property bool editing: false
                        width: ListView.view.width
                        padding: 4
                        leftPadding: 10
                        highlighted: conversationId === chat.currentConversation
                        // Mientras carga o responde no se cambia de conversación.
                        enabled: chat.state !== ChatSession.Loading && chat.state !== ChatSession.Generating
                        onClicked: if (!editing) chat.openConversation(conversationId)
                        onDoubleClicked: editing = true

                        background: Rectangle {
                            radius: Theme.radius
                            color: row.highlighted || row.hovered ? Theme.surface : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 2
                            ColumnLayout {
                                spacing: 1
                                Layout.fillWidth: true
                                Label {
                                    visible: !row.editing
                                    text: row.title
                                    elide: Text.ElideRight
                                    font.pixelSize: Theme.fontSize
                                    color: !row.enabled ? Theme.textDim : Theme.text
                                    Layout.fillWidth: true
                                }
                                // Intro (o salir del campo) lo guarda; Esc lo deja como estaba.
                                HxField {
                                    id: renameField
                                    objectName: "renameField"
                                    visible: row.editing
                                    padding: 3
                                    leftPadding: 6
                                    Layout.fillWidth: true
                                    onVisibleChanged: if (visible) {
                                        text = row.title
                                        selectAll()
                                        forceActiveFocus()
                                    }
                                    onEditingFinished: {
                                        if (!row.editing)
                                            return
                                        row.editing = false
                                        chat.renameConversation(row.conversationId, text)
                                    }
                                    Keys.onEscapePressed: row.editing = false
                                }
                                // En una búsqueda: dónde salió lo buscado.
                                Label {
                                    objectName: "conversationSnippet"
                                    visible: row.snippet !== "" && !row.editing
                                    text: row.snippet
                                    elide: Text.ElideRight
                                    font.pixelSize: Theme.fontSmall
                                    color: Theme.textDim
                                    Layout.fillWidth: true
                                }
                            }
                            HxButton {
                                objectName: "renameConversation"
                                kind: "quiet"
                                text: "✎"
                                font.pixelSize: Theme.fontSmall
                                padding: 4
                                leftPadding: 6
                                rightPadding: 6
                                hint: qsTr("Rename")
                                visible: !row.editing
                                opacity: row.hovered || row.highlighted ? 1 : 0
                                onClicked: row.editing = true
                            }
                            HxButton {
                                objectName: "deleteConversation"
                                kind: "quiet"
                                text: "✕"
                                font.pixelSize: Theme.fontSmall
                                padding: 4
                                leftPadding: 6
                                rightPadding: 6
                                hint: qsTr("Delete")
                                visible: !row.editing
                                // Solo se enseña en la fila por la que pasa el ratón.
                                opacity: row.hovered || row.highlighted ? 1 : 0
                                onClicked: {
                                    confirmDelete.target = row.conversationId
                                    confirmDelete.targetTitle = row.title
                                    confirmDelete.open()
                                }
                            }
                        }
                    }
                }
                Item {
                    visible: !chat.persistent
                    Layout.fillHeight: true
                }

                // Una raya separa de la lista el pie de la barra (aviso de
                // versión nueva, si lo hay, y Ajustes).
                Rectangle {
                    objectName: "sidebarFooterLine"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 4
                    Layout.bottomMargin: 4
                    color: Theme.hairline
                }

                // Hay una versión nueva de Hex: se dice aquí, sin molestar, y
                // lleva a Ajustes › Actualizaciones.
                HxButton {
                    objectName: "updateNotice"
                    visible: window.anyUpdate
                    kind: "quiet"
                    align: Text.AlignLeft
                    text: window.updater.updateAvailable && window.engineUpdate
                          ? qsTr("Hex and engine updates")
                          : window.updater.updateAvailable ? qsTr("Hex %1 is available").arg(window.updater.available.version || "")
                          : qsTr("Engine %1 is available").arg(window.engines.available.version || "")
                    leftPadding: 11 + 16 + 9
                    Layout.fillWidth: true
                    onClicked: {
                        window.settingsSection = 6
                        window.showSettings = true
                    }
                    HxIcon {
                        x: 11
                        anchors.verticalCenter: parent.verticalCenter
                        name: "refresh-cw"
                        tone: Theme.accent
                    }
                }
                HxButton {
                    objectName: "openSettings"
                    kind: "quiet"
                    quietText: Theme.text
                    align: Text.AlignLeft
                    text: qsTr("Settings")
                    leftPadding: 11 + 16 + 9
                    Layout.fillWidth: true
                    onClicked: window.showSettings = true
                    GearIcon {
                        objectName: "settingsGear"
                        x: 11
                        anchors.verticalCenter: parent.verticalCenter
                        tone: Theme.text
                    }
                }
            }

            // Con los ajustes: su menú.
            // Arriba, volver; debajo, las secciones por grupos, con la elegida
            // pintada del acento.
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 2
                visible: window.showSettings

                HxButton {
                    objectName: "closeSettings"
                    align: Text.AlignLeft
                    text: "←  " + qsTr("Back to the conversation")
                    hint: qsTr("Back to the conversation")
                    padding: 6
                    leftPadding: 12
                    rightPadding: 14
                    Layout.bottomMargin: 8
                    onClicked: window.showSettings = false
                }
                Repeater {
                    model: window.sections
                    ColumnLayout {
                        id: sectionEntry
                        required property var modelData
                        required property int index
                        // El nombre del grupo, encima de su primera sección.
                        readonly property bool opensGroup: index === 0
                                                           || window.sections[index - 1].group !== modelData.group
                        readonly property bool chosen: modelData.page === window.settingsSection
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            visible: sectionEntry.opensGroup
                            text: sectionEntry.modelData.group
                            font.pixelSize: Theme.fontSmall + 1
                            color: Theme.textMuted
                            leftPadding: 10
                            topPadding: sectionEntry.index === 0 ? 6 : 16
                            bottomPadding: 4
                        }
                        AbstractButton {
                            id: sectionButton
                            objectName: "settingsSection"
                            text: sectionEntry.modelData.name
                            enabled: sectionEntry.modelData.ready
                            checked: sectionEntry.chosen
                            Layout.fillWidth: true
                            implicitHeight: 36
                            Accessible.name: text
                            onClicked: window.settingsSection = sectionEntry.modelData.page
                            background: Rectangle {
                                radius: Theme.radius
                                color: sectionEntry.chosen ? Theme.accent
                                     : sectionButton.hovered && sectionButton.enabled ? Theme.surface : "transparent"
                            }
                            contentItem: Text {
                                text: sectionButton.text
                                leftPadding: 10 + 16 + 10
                                font.pixelSize: Theme.fontSize + 1
                                font.weight: sectionEntry.chosen ? Font.Medium : Font.Normal
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                                color: sectionEntry.chosen ? Theme.accentText
                                     : !sectionButton.enabled ? Theme.textDim
                                     : Theme.text
                            }
                            HxIcon {
                                x: 10
                                anchors.verticalCenter: parent.verticalCenter
                                name: sectionEntry.modelData.icon
                                tone: sectionButton.contentItem.color
                            }
                        }
                    }
                }
                Item { Layout.fillHeight: true }
            }
        }

        // ---- Ajustes ----
        ColumnLayout {
            visible: window.showSettings
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            UpdateBanner {}
        SettingsView {
            objectName: "settingsView"
            visible: window.showSettings
            chat: window.chat
            settings: window.settings
            models: window.models
            loadedModelName: window.loadedModelName
            engineManager: window.engines
            updater: window.updater
            memory: window.memory
            section: window.settingsSection
            onSectionRequested: page => window.settingsSection = page
            title: window.settingsTitle
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
        }

        // ---- Conversación ----
        ColumnLayout {
            id: conversation
            visible: !window.showSettings
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // La columna de lectura: el mismo ancho para mensajes, avisos y escritura.
            readonly property int column: Math.max(200, Math.min(width - 48, Theme.readingWidth))

            UpdateBanner {}

            // ---- Motor y modelo ----
            // El icono de Héctor late mientras carga el modelo y se queda fijo, con
            // el nombre del modelo al lado, cuando está listo.
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                // Con la barra plegada, en la esquina están sus dos botones.
                Layout.leftMargin: window.sidebarOpen ? 14 : 92
                Layout.rightMargin: 18
                spacing: 10

                Rectangle {
                    id: engineIcon
                    objectName: "engineIcon"
                    readonly property bool loading: chat.state === ChatSession.Loading
                    width: 24
                    height: 24
                    // Solo el caballo, sin marco: el dibujo es blanco sobre
                    // transparente y se tiñe con el color del texto del tema.
                    color: "transparent"
                    opacity: (chat.state === ChatSession.Ready && !chat.asleep) || chat.state === ChatSession.Generating ? 1 : 0.4
                    Image {
                        id: horse
                        anchors.fill: parent
                        source: "assets/hector.png"
                        sourceSize.width: 96
                        sourceSize.height: 96
                        smooth: true
                        mipmap: true
                        visible: false
                    }
                    MultiEffect {
                        anchors.fill: horse
                        source: horse
                        colorization: 1
                        colorizationColor: Theme.textSoft
                    }
                    SequentialAnimation on opacity {
                        running: engineIcon.loading
                        loops: Animation.Infinite
                        alwaysRunToEnd: true
                        NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 0.3; duration: 900; easing.type: Easing.InOutSine }
                    }
                }
                // El modelo de texto, con una nota; al lado, el de imagen. Los dos
                // iconos del mismo tamaño.
                Row {
                    objectName: "textModelInfo"
                    visible: chat.architecture !== "" && chat.state !== ChatSession.Loading
                    spacing: 5
                    HxIcon {
                        objectName: "textModelIcon"
                        anchors.verticalCenter: parent.verticalCenter
                        name: "file-text"
                        size: 14
                        tone: Theme.textSoft
                    }
                    Label {
                        objectName: "modelInfo"
                        anchors.verticalCenter: parent.verticalCenter
                        font.pixelSize: Theme.fontSmall + 1
                        color: Theme.text
                        textFormat: Text.PlainText
                        text: (chat.vision ? qsTr("%1 · vision") : qsTr("%1 · text only")).arg(window.loadedModelName)
                    }
                    HoverHandler { id: textModelHover }
                    ToolTip.visible: textModelHover.hovered
                    ToolTip.text: qsTr("Text model")
                    ToolTip.delay: 400
                }
                // El modelo de imagen elegido, discreto: un icono y su nombre.
                Row {
                    objectName: "imageModelInfo"
                    visible: window.settings.imageModelPath !== "" && chat.architecture !== "" && chat.state !== ChatSession.Loading
                    spacing: 5
                    HxIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "image"
                        size: 14
                        tone: Theme.textDim
                    }
                    Label {
                        objectName: "imageModelName"
                        anchors.verticalCenter: parent.verticalCenter
                        font.pixelSize: Theme.fontSmall + 1
                        color: Theme.textDim
                        textFormat: Text.PlainText
                        text: window.modelName(window.settings.imageModelPath)
                    }
                    HoverHandler { id: imageModelHover }
                    ToolTip.visible: imageModelHover.hovered
                    ToolTip.text: qsTr("Image model")
                    ToolTip.delay: 400
                }
                Label {
                    objectName: "status"
                    // Listo no hace falta decirlo: lo dice el icono.
                    visible: chat.state !== ChatSession.Ready || chat.asleep || !window.settings.configured
                    text: window.statusText()
                    font.pixelSize: Theme.fontSmall
                    color: chat.state === ChatSession.Failed ? Theme.danger : Theme.textDim
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Item { Layout.fillWidth: true }

                // Cuánto contexto lleva usado la conversación (el rosco y en
                // números), cuántas veces se ha recortado para caber (solo si
                // alguna) y a qué velocidad salió la última respuesta.
                Row {
                    id: gauge
                    objectName: "contextGauge"
                    readonly property real used: chat.contextLength > 0
                                                 ? Math.min(1, chat.contextUsed / chat.contextLength) : 0
                    visible: chat.architecture !== "" && chat.state !== ChatSession.Loading
                    spacing: 8
                    HoverHandler { id: gaugeHover }
                    ToolTip.visible: gaugeHover.hovered
                    ToolTip.delay: 300
                    ToolTip.text: qsTr("context %1 / %2").arg(chat.contextUsed).arg(chat.contextLength)
                                  + "\n" + qsTr("Times trimmed to fit: %1").arg(chat.compactions)

                    Shape {
                        width: 18
                        height: 18
                        anchors.verticalCenter: parent.verticalCenter
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: Theme.surfaceHover
                            strokeWidth: 2.6
                            fillColor: "transparent"
                            PathAngleArc { centerX: 9; centerY: 9; radiusX: 7.4; radiusY: 7.4; startAngle: 0; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: gauge.used > 0.9 ? Theme.danger : Theme.accent
                            strokeWidth: 2.6
                            capStyle: ShapePath.RoundCap
                            fillColor: "transparent"
                            PathAngleArc {
                                centerX: 9; centerY: 9; radiusX: 7.4; radiusY: 7.4
                                startAngle: -90
                                sweepAngle: 360 * gauge.used
                            }
                        }
                    }
                    Label {
                        objectName: "contextNumbers"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: chat.contextLength > 0
                        text: window.tokenCount(chat.contextUsed) + " / " + window.tokenCount(chat.contextLength)
                        font.pixelSize: Theme.fontSmall
                        font.features: { "tnum": 1 }
                        color: Theme.textMuted
                    }
                    HxIcon {
                        visible: chat.compactions > 0
                        anchors.verticalCenter: parent.verticalCenter
                        name: "refresh-cw"
                        size: 12
                        tone: Theme.textMuted
                    }
                    Label {
                        objectName: "compactions"
                        visible: chat.compactions > 0
                        anchors.verticalCenter: parent.verticalCenter
                        leftPadding: -4
                        text: chat.compactions
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textMuted
                    }
                    Label {
                        objectName: "speed"
                        visible: chat.tokensPerSecond > 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: "·  " + qsTr("%1 tok/s").arg(chat.tokensPerSecond.toFixed(1))
                        font.pixelSize: Theme.fontSmall
                        font.features: { "tnum": 1 }
                        color: Theme.textMuted
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.hairline
            }

            Label {
                objectName: "storageError"
                visible: window.storageError !== ""
                text: qsTr("Conversations are not being saved: %1").arg(window.storageError)
                font.pixelSize: Theme.fontSmall
                color: Theme.danger
                wrapMode: Text.Wrap
                topPadding: 10
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: conversation.column
            }
            Label {
                objectName: "trimmed"
                visible: chat.trimmedMessages > 0
                text: qsTr("Older messages no longer sent to the model, to fit its context: %1").arg(chat.trimmedMessages)
                font.pixelSize: Theme.fontSmall
                color: Theme.textDim
                wrapMode: Text.Wrap
                topPadding: 10
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: conversation.column
            }

            ListView {
                id: list
                objectName: "messages"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 36
                topMargin: 24
                footer: Item { height: 40 }
                model: chat.messages
                onCountChanged: positionViewAtEnd()
                onContentHeightChanged: if (chat.state === ChatSession.Generating) positionViewAtEnd()
                ScrollBar.vertical: ScrollBar {}

                // Soltar ficheros sobre la conversación los adjunta.
                DropArea {
                    anchors.fill: parent
                    onDropped: drop => {
                        if (drop.hasUrls && drop.urls.length > 0) {
                            window.attach(drop.urls)
                            drop.accept()
                        }
                    }
                }

                // Sin mensajes: el logo de Hex, tenue, en el centro.
                Item {
                    objectName: "emptyLogo"
                    anchors.centerIn: parent
                    visible: list.count === 0
                    width: 120
                    height: 120
                    Image {
                        id: emptyLogo
                        anchors.fill: parent
                        source: "assets/hex-logo.png"
                        sourceSize.width: 256
                        sourceSize.height: 256
                        smooth: true
                        mipmap: true
                        visible: false
                    }
                    MultiEffect {
                        anchors.fill: emptyLogo
                        source: emptyLogo
                        colorization: 1
                        colorizationColor: Theme.hairline
                    }
                }

                delegate: Item {
                    id: entry
                    required property string role
                    required property string text
                    required property string note
                    required property var images
                    required property var documents
                    required property string activity
                    required property string activityKind
                    required property var sources
                    required property var files
                    required property var generated
                    required property var toolsUsed
                    // La memoria guardó algo de este mensaje: un disquete al lado.
                    required property bool remembered
                    // Hay una imagen creándose: su recuadro ya dice qué se está haciendo.
                    readonly property bool drawing: generated.some(g => g.pending === true)
                    required property string thinking
                    required property int index
                    width: ListView.view.width
                    height: body.height

                    Column {
                        id: body
                        width: conversation.column
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 6

                        readonly property bool mine: entry.role === "user"

                        // Lo de la persona va a la derecha, en una burbuja; lo del
                        // modelo, suelto y a todo el ancho de la columna.
                        Flow {
                            width: parent.width
                            spacing: 6
                            visible: entry.images.length > 0
                            layoutDirection: body.mine ? Qt.RightToLeft : Qt.LeftToRight
                            Repeater {
                                model: entry.images
                                Image {
                                    required property string modelData
                                    objectName: "messageImage"
                                    source: modelData
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectFit
                                    // Sin agrandar una imagen pequeña ni decodificar entera una enorme.
                                    sourceSize.width: 720
                                    width: Math.min(entry.images.length > 1 ? 220 : 360, body.width, implicitWidth)
                                    height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0
                                }
                            }
                        }
                        // Los documentos que acompañan al mensaje: solo su nombre.
                        Flow {
                            width: parent.width
                            spacing: 6
                            visible: entry.documents.length > 0
                            layoutDirection: Qt.RightToLeft
                            Repeater {
                                model: entry.documents
                                DocumentChip {
                                    required property var modelData
                                    objectName: "messageDocument"
                                    name: modelData.name
                                    truncated: modelData.truncated
                                }
                            }
                        }
                        // El razonamiento del modelo, plegado: se abre al pulsarlo.
                        Column {
                            id: thought
                            objectName: "thinkingBlock"
                            property bool open: false
                            // Aún no ha empezado a contestar: está razonando.
                            readonly property bool busy: chat.state === ChatSession.Generating
                                                         && entry.index === list.count - 1 && entry.text === ""
                            property string text: entry.thinking
                            visible: !body.mine && entry.thinking !== ""
                            width: parent.width
                            spacing: 4
                            bottomPadding: 6

                            HxButton {
                                objectName: "thinkingToggle"
                                kind: "quiet"
                                x: -8
                                padding: 4
                                leftPadding: 8
                                rightPadding: 8
                                font.pixelSize: Theme.fontSmall
                                text: (thought.open ? "▾  " : "▸  ")
                                      + (thought.busy ? qsTr("Thinking…") : qsTr("Thought process"))
                                onClicked: thought.open = !thought.open
                            }
                            Row {
                                visible: thought.open
                                width: parent.width
                                spacing: 12
                                Rectangle {
                                    width: 2
                                    height: thoughtText.height
                                    radius: 1
                                    color: Theme.hairline
                                }
                                TextEdit {
                                    id: thoughtText
                                    width: parent.width - 14
                                    text: thought.open ? entry.thinking : ""
                                    wrapMode: TextEdit.Wrap
                                    readOnly: true
                                    selectByMouse: true
                                    textFormat: TextEdit.PlainText
                                    font.pixelSize: 13
                                    color: Theme.textMuted
                                    selectionColor: Theme.accent
                                    selectedTextColor: Theme.accentText
                                }
                            }
                        }
                        Rectangle {
                            objectName: "userBubble"
                            visible: body.mine && entry.text !== ""
                            anchors.right: parent.right
                            width: Math.min(mineText.implicitWidth + 32, Math.round(body.width * 0.8))
                            height: mineText.height + 22
                            radius: 16
                            color: Theme.surface
                            // Sin texto, solo el disquete: lo guardado se ve
                            // en Configuración › Memoria.
                            HxIcon {
                                objectName: "rememberedMark"
                                visible: entry.remembered
                                name: "save"
                                size: 14
                                tone: Theme.textMuted
                                anchors.right: parent.left
                                anchors.rightMargin: 8
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 6
                                HoverHandler { id: rememberedHover }
                                ToolTip.text: qsTr("Saved to memory")
                                ToolTip.visible: rememberedHover.hovered
                                ToolTip.delay: 500
                            }
                            TextEdit {
                                id: mineText
                                x: 16
                                y: 11
                                width: parent.width - 32
                                text: body.mine ? entry.text : ""
                                wrapMode: TextEdit.Wrap
                                readOnly: true
                                selectByMouse: true
                                textFormat: TextEdit.PlainText
                                font.pixelSize: 15
                                color: Theme.text
                                selectionColor: Theme.accent
                                selectedTextColor: Theme.accentText
                            }
                        }
                        // La imagen que se está creando: un recuadro de su mismo tamaño
                        // con el logo de Hex girando, lo que se está haciendo y el tanto
                        // por ciento en una esquina. Va fuera de la lista de imágenes para
                        // que el progreso no lo rehaga (y no se reinicie el giro).
                        Rectangle {
                            id: drawingBox
                            objectName: "imageInProgress"
                            readonly property var job: entry.generated.find(g => g.pending === true) || null
                            visible: !body.mine && job !== null
                            width: Math.min(512, body.width)
                            height: job && job.width > 0 ? Math.round(width * job.height / job.width) : width
                            radius: 12
                            color: Theme.surface
                            border.color: Theme.hairline
                            Item {
                                id: drawingLogo
                                anchors.centerIn: parent
                                anchors.verticalCenterOffset: -12
                                width: Math.min(88, drawingBox.height / 3)
                                height: width
                                Image {
                                    id: drawingLogoImage
                                    anchors.fill: parent
                                    source: "assets/hex-logo.png"
                                    sourceSize.width: 256
                                    sourceSize.height: 256
                                    smooth: true
                                    mipmap: true
                                    visible: false
                                }
                                MultiEffect {
                                    anchors.fill: parent
                                    source: drawingLogoImage
                                    colorization: 1
                                    colorizationColor: Theme.textSoft
                                }
                                // Gira despacio y late mientras se crea.
                                RotationAnimation on rotation {
                                    running: drawingBox.visible
                                    from: 0
                                    to: 360
                                    duration: 6000
                                    loops: Animation.Infinite
                                }
                                SequentialAnimation on opacity {
                                    running: drawingBox.visible
                                    loops: Animation.Infinite
                                    NumberAnimation { to: 0.4; duration: 900; easing.type: Easing.InOutSine }
                                    NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
                                }
                            }
                            Label {
                                objectName: "imageInProgressText"
                                anchors.top: drawingLogo.bottom
                                anchors.topMargin: 16
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: parent.width - 24
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                // Los pasos ya van en la esquina.
                                text: entry.activity.replace(/\s+\d+\s+\S+\s+\d+$/, "")
                                font.pixelSize: Theme.fontSmall
                                color: Theme.textDim
                            }
                            Label {
                                objectName: "imageProgress"
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 12
                                visible: text !== ""
                                text: drawingBox.job && drawingBox.job.steps > 0
                                      ? Math.round(100 * drawingBox.job.step / drawingBox.job.steps) + " %" : ""
                                font.pixelSize: Theme.fontSmall
                                font.features: { "tnum": 1 }
                                color: Theme.textSoft
                            }
                        }
                        // Las imágenes que creó el modelo, encima de su respuesta: cada una
                        // con lo que se usó para hacerla, plegado, y para guardarla. Con
                        // las esquinas redondeadas; pulsarla la abre entera con el visor.
                        Repeater {
                            model: body.mine ? [] : entry.generated.filter(g => g.pending !== true)
                            Column {
                                id: picture
                                objectName: "generatedImage"
                                required property var modelData
                                readonly property real shownWidth: Math.min(512, body.width)
                                readonly property real shownHeight: modelData.width > 0
                                    ? Math.round(shownWidth * modelData.height / modelData.width) : shownWidth
                                property bool details: false
                                width: body.width
                                spacing: 4
                                bottomPadding: 8
                                Item {
                                    objectName: "generatedPicture"
                                    width: picture.shownWidth
                                    height: picture.shownHeight
                                    // La imagen y, abajo, un degradado oscuro para los botones;
                                    // las dos con las esquinas redondeadas.
                                    Item {
                                        id: pictureContent
                                        anchors.fill: parent
                                        visible: false
                                        layer.enabled: true
                                        // Con fondo transparente, cuadros detrás, como en los editores.
                                        Canvas {
                                            anchors.fill: parent
                                            visible: picture.modelData.transparent === true
                                            onPaint: {
                                                const ctx = getContext("2d")
                                                const side = 12
                                                for (let y = 0; y < height; y += side)
                                                    for (let x = 0; x < width; x += side) {
                                                        ctx.fillStyle = ((x + y) / side) % 2 === 0 ? "#4a4a4a" : "#3a3a3a"
                                                        ctx.fillRect(x, y, side, side)
                                                    }
                                            }
                                        }
                                        Image {
                                            anchors.fill: parent
                                            source: picture.modelData.url
                                            asynchronous: true
                                            fillMode: Image.PreserveAspectCrop
                                            sourceSize.width: 1024
                                        }
                                        Rectangle {
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            height: Math.min(64, parent.height / 3)
                                            gradient: Gradient {
                                                GradientStop { position: 0; color: "transparent" }
                                                GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.6) }
                                            }
                                        }
                                    }
                                    Rectangle {
                                        id: pictureMask
                                        anchors.fill: parent
                                        radius: 12
                                        visible: false
                                        layer.enabled: true
                                    }
                                    MultiEffect {
                                        anchors.fill: parent
                                        source: pictureContent
                                        maskEnabled: true
                                        maskSource: pictureMask
                                        maskThresholdMin: 0.5
                                        maskSpreadAtMin: 1.0
                                    }
                                    // Pulsar la imagen la abre en grande.
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: window.showImage(picture.modelData)
                                    }
                                    Row {
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 8
                                        spacing: 2
                                        PictureButton {
                                            objectName: "imageDetailsToggle"
                                            icon: "info"
                                            hint: qsTr("How the image was made")
                                            active: picture.details
                                            onClicked: picture.details = !picture.details
                                        }
                                        PictureButton {
                                            objectName: "saveImage"
                                            icon: "download"
                                            hint: qsTr("Save the image where you choose")
                                            onClicked: window.askToSaveImage(picture.modelData)
                                        }
                                        PictureButton {
                                            objectName: "enlargeImage"
                                            icon: "maximize-2"
                                            hint: qsTr("Enlarge")
                                            onClicked: window.showImage(picture.modelData)
                                        }
                                    }
                                }
                                Label {
                                    objectName: "downloadNote"
                                    readonly property string note: window.downloadNotes[picture.modelData.url] || ""
                                    visible: note !== ""
                                    text: note
                                    font.pixelSize: Theme.fontSmall
                                    color: Theme.textMuted
                                    elide: Text.ElideMiddle
                                    width: Math.min(implicitWidth, picture.shownWidth)
                                }
                                TextEdit {
                                    objectName: "imageDetails"
                                    visible: picture.details
                                    width: Math.min(560, body.width)
                                    readOnly: true
                                    selectByMouse: true
                                    wrapMode: TextEdit.Wrap
                                    textFormat: TextEdit.PlainText
                                    font.pixelSize: Theme.fontSmall
                                    color: Theme.textSoft
                                    selectionColor: Theme.accent
                                    selectedTextColor: Theme.accentText
                                    text: [picture.modelData.request ? qsTr("You asked: %1").arg(picture.modelData.request) : "",
                                           qsTr("Prompt: %1").arg(picture.modelData.prompt),
                                           qsTr("Seed: %1  ·  Size: %2×%3  ·  Steps: %4").arg(picture.modelData.seed)
                                               .arg(picture.modelData.width).arg(picture.modelData.height).arg(picture.modelData.steps),
                                           qsTr("Model: %1  ·  %2 s").arg(picture.modelData.model)
                                               .arg(Number(picture.modelData.seconds).toLocaleString(Qt.locale(), "f", 1)),
                                           picture.modelData.edited ? qsTr("Made by changing the previous image") : ""]
                                          .filter(line => line !== "").join("\n")
                                }
                            }
                        }
                        // Lo que usó para responder, cuando ya ha terminado: queda con la
                        // respuesta, también al reabrir la conversación.
                        Row {
                            objectName: "toolsUsed"
                            visible: !body.mine && entry.activity === "" && entry.toolsUsed.length > 0
                            spacing: 6
                            bottomPadding: 4
                            HxIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "wrench"
                                size: 12
                                tone: Theme.textMuted
                            }
                            Label {
                                objectName: "toolsUsedText"
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, body.width - 20)
                                elide: Text.ElideRight
                                font.pixelSize: Theme.fontSmall
                                color: Theme.textMuted
                                text: window.toolsUsedText(entry.toolsUsed)
                            }
                        }
                        // La búsqueda en la web, encima de la respuesta: mientras se
                        // busca y se lee, lo que se está haciendo; después, cuántas
                        // páginas se visitaron. Pulsarlo las despliega: cada una se abre
                        // en el navegador, y un PDF se puede guardar.
                        Column {
                            id: webBlock
                            objectName: "sources"
                            property bool open: false
                            readonly property bool working: entry.activity !== ""
                            readonly property int count: entry.sources.length
                            visible: !body.mine && ((working && !entry.drawing) || count > 0)
                            width: parent.width
                            spacing: 0
                            bottomPadding: 6

                            HxButton {
                                objectName: "sourcesToggle"
                                kind: "quiet"
                                x: -8
                                padding: 4
                                leftPadding: 30
                                rightPadding: 8
                                font.pixelSize: Theme.fontSmall
                                text: webBlock.working ? entry.activity
                                      : qsTr("Pages visited: %1").arg(webBlock.count) + (webBlock.open ? "  ▾" : "  ▸")
                                onClicked: if (!webBlock.working) webBlock.open = !webBlock.open
                                // Con un documento, la hoja; con una imagen, el cuadro; con la web, el globo.
                                Item {
                                    readonly property bool document: webBlock.working && entry.activityKind === "document"
                                    readonly property bool picture: webBlock.working && entry.activityKind === "image"
                                    x: 8
                                    width: 14
                                    height: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                    // Late mientras trabaja.
                                    SequentialAnimation on opacity {
                                        running: webBlock.working
                                        loops: Animation.Infinite
                                        alwaysRunToEnd: true
                                        NumberAnimation { to: 0.35; duration: 600 }
                                        NumberAnimation { to: 1; duration: 600 }
                                    }
                                    WebIcon {
                                        objectName: "webIcon"
                                        visible: !parent.document && !parent.picture
                                    }
                                    // Con una imagen, el logo de Hex pequeño, girando.
                                    Item {
                                        id: smallSpinner
                                        objectName: "imageIcon"
                                        visible: parent.picture
                                        anchors.fill: parent
                                        Image {
                                            id: smallLogo
                                            anchors.fill: parent
                                            source: "assets/hex-logo.png"
                                            sourceSize.width: 64
                                            sourceSize.height: 64
                                            smooth: true
                                            mipmap: true
                                            visible: false
                                        }
                                        MultiEffect {
                                            anchors.fill: parent
                                            source: smallLogo
                                            colorization: 1
                                            colorizationColor: Theme.textSoft
                                        }
                                        RotationAnimation on rotation {
                                            running: smallSpinner.visible
                                            from: 0
                                            to: 360
                                            duration: 2400
                                            loops: Animation.Infinite
                                        }
                                    }
                                    DocumentIcon {
                                        objectName: "documentIcon"
                                        visible: parent.document
                                    }
                                }
                            }
                            Column {
                                objectName: "sourceList"
                                visible: webBlock.open && !webBlock.working
                                leftPadding: 14
                                Repeater {
                                    model: entry.sources
                                    Row {
                                        id: source
                                        required property var modelData
                                        required property int index
                                        spacing: 4
                                        HxButton {
                                            objectName: "sourceLink"
                                            kind: "quiet"
                                            padding: 3
                                            leftPadding: 8
                                            rightPadding: 8
                                            font.pixelSize: Theme.fontSmall
                                            text: "[" + (source.index + 1) + "]  "
                                                  + (source.modelData.title.length > 70
                                                     ? source.modelData.title.substring(0, 69) + "…" : source.modelData.title)
                                                  + "  ·  " + source.modelData.host
                                            hint: source.modelData.url
                                            onClicked: Qt.openUrlExternally(source.modelData.url)
                                        }
                                        HxButton {
                                            objectName: "saveSource"
                                            visible: source.modelData.pdf
                                            kind: "quiet"
                                            padding: 3
                                            leftPadding: 8
                                            rightPadding: 8
                                            font.pixelSize: Theme.fontSmall
                                            text: qsTr("Save PDF…")
                                            hint: qsTr("Download this file from %1 and save it where you choose").arg(source.modelData.host)
                                            onClicked: window.askToSave(source.modelData.url)
                                        }
                                        Label {
                                            objectName: "downloadNote"
                                            readonly property string note: window.downloadNotes[source.modelData.url] || ""
                                            visible: note !== ""
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: note
                                            font.pixelSize: Theme.fontSmall
                                            color: Theme.textMuted
                                            elide: Text.ElideMiddle
                                            width: Math.min(implicitWidth, 320)
                                        }
                                    }
                                }
                            }
                        }
                        // El modelo escribe en Markdown: negritas, listas, código.
                        // Se pinta a trozos: el texto, y cada bloque de código en
                        // su recuadro, con sus colores y para copiarlo o guardarlo.
                        Column {
                            id: answer
                            readonly property var pieces: body.mine ? [] : Markdown.pieces(entry.text, Theme.light, String(Theme.accent))
                            visible: !body.mine
                            width: parent.width
                            spacing: 12
                            Repeater {
                                model: answer.pieces.length
                                Loader {
                                    required property int index
                                    readonly property var piece: answer.pieces[index] || ({})
                                    readonly property real maxWidth: answer.width
                                    // El texto ocupa la columna; el código, lo que mida,
                                    // centrado en la columna.
                                    width: piece.code ? implicitWidth : answer.width
                                    x: piece.code ? Math.round((answer.width - width) / 2) : 0
                                    sourceComponent: piece.code ? codePiece : textPiece
                                }
                            }
                        }
                        // Los archivos que el modelo le ofrece, debajo de la respuesta.
                        Column {
                            objectName: "offeredFiles"
                            visible: !body.mine && entry.files.length > 0
                            width: parent.width
                            spacing: 6
                            topPadding: 2
                            Repeater {
                                model: entry.files
                                Column {
                                    required property var modelData
                                    spacing: 4
                                    FileCard {
                                        objectName: "offeredFile"
                                        file: parent.modelData
                                    }
                                    Label {
                                        objectName: "downloadNote"
                                        readonly property string note: window.downloadNotes[parent.modelData.url] || ""
                                        visible: note !== ""
                                        text: note
                                        leftPadding: 2
                                        font.pixelSize: Theme.fontSmall
                                        color: Theme.textMuted
                                        elide: Text.ElideMiddle
                                        width: Math.min(implicitWidth, body.width)
                                    }
                                }
                            }
                        }
                        Label {
                            visible: entry.note !== ""
                            text: window.noteText(entry.note)
                            font.pixelSize: Theme.fontSmall
                            color: Theme.textDim
                            wrapMode: Text.Wrap
                            width: parent.width
                        }
                    }
                }
            }

            // Con el contexto casi lleno, un aviso encima de la caja: es cuando
            // importa, y el rosco de arriba queda lejos mientras se escribe.
            Label {
                objectName: "contextLow"
                visible: chat.contextLength > 0 && chat.contextUsed / chat.contextLength > 0.85
                text: qsTr("Little context left: the oldest turns will stop being sent to the model to make room.")
                font.pixelSize: Theme.fontSmall
                color: Theme.textMuted
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                bottomPadding: 8
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: conversation.column
            }

            // ---- Escritura ----
            Rectangle {
                id: composerBox
                objectName: "composerBox"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: conversation.column
                Layout.preferredHeight: composer.implicitHeight + 16
                Layout.bottomMargin: 14

                radius: 14
                color: Theme.surface
                border.width: input.activeFocus ? 1 : 0
                border.color: Theme.hairline

                ColumnLayout {
                    id: composer
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 6

                    // Las imágenes elegidas para el mensaje siguiente.
                    Flow {
                        visible: window.attachedImages.length > 0
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        spacing: 10
                        Repeater {
                            model: window.attachedImages
                            Row {
                                id: chosen
                                required property string modelData
                                required property int index
                                spacing: 6
                                Image {
                                    source: chosen.modelData
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectFit
                                    sourceSize.height: 112
                                    height: 56
                                    width: implicitHeight > 0 ? 56 * implicitWidth / implicitHeight : 56
                                }
                                Label {
                                    objectName: "attachmentName"
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: window.fileName(chosen.modelData)
                                    elide: Text.ElideMiddle
                                    font.pixelSize: Theme.fontSmall
                                    color: Theme.textSoft
                                    width: Math.min(implicitWidth, 180)
                                }
                                HxButton {
                                    objectName: "removeAttachment"
                                    anchors.verticalCenter: parent.verticalCenter
                                    kind: "quiet"
                                    text: "✕"
                                    font.pixelSize: Theme.fontSmall
                                    padding: 4
                                    leftPadding: 6
                                    rightPadding: 6
                                    hint: qsTr("Remove image")
                                    onClicked: window.detach(chosen.index)
                                }
                            }
                        }
                    }

                    // Y los documentos.
                    Flow {
                        visible: window.attachedDocuments.length > 0
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        spacing: 8
                        Repeater {
                            model: window.attachedDocuments
                            DocumentChip {
                                required property string modelData
                                required property int index
                                objectName: "attachedDocument"
                                color: Theme.window
                                name: window.fileName(modelData)
                                removable: true
                                onRemoved: window.detachDocument(index)
                            }
                        }
                    }

                    // Una sola fila (el +, lo que se escribe, el pensamiento y
                    // Enviar) mientras el texto quepa en ella; si no cabe, o
                    // lleva saltos de línea, el texto arriba y los botones abajo.
                    TextMetrics {
                        id: inputMetrics
                        font: input.font
                        text: input.text
                    }
                    GridLayout {
                        id: composerGrid
                        readonly property real sideWidth: plusButton.implicitWidth
                                                          + (thinkingButton.visible ? thinkingButton.implicitWidth + columnSpacing : 0)
                                                          + sendCell.implicitWidth + 2 * columnSpacing + 24
                        readonly property bool expanded: input.text.indexOf("\n") >= 0
                                                         || inputMetrics.advanceWidth > width - sideWidth
                        objectName: "composerGrid"
                        Layout.fillWidth: true
                        columns: 4
                        rowSpacing: 4
                        columnSpacing: 8

                        // El +: adjuntar archivos.
                        AbstractButton {
                            id: plusButton
                            objectName: "attach"
                            Layout.row: composerGrid.expanded ? 1 : 0
                            Layout.column: 0
                            Layout.alignment: Qt.AlignVCenter
                            implicitWidth: 34
                            implicitHeight: 34
                            enabled: chat.state === ChatSession.Ready
                            // Documentos siempre; imágenes, solo con un modelo que ve.
                            readonly property string hint: chat.vision ? qsTr("Attach images, PDF or text")
                                                                       : qsTr("Attach PDF or text")
                            Accessible.name: hint
                            ToolTip.text: hint
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            onClicked: imageDialog.open()
                            background: Rectangle {
                                radius: height / 2
                                color: plusButton.hovered && plusButton.enabled ? Theme.surfaceHover : "transparent"
                            }
                            contentItem: Item {
                                // Una cruz dibujada, para que quede centrada con cualquier letra.
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 14
                                    height: 1.6
                                    radius: 1
                                    color: plusButton.enabled ? Theme.textSoft : Theme.textDim
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 1.6
                                    height: 14
                                    radius: 1
                                    color: plusButton.enabled ? Theme.textSoft : Theme.textDim
                                }
                            }
                        }

                        ScrollView {
                            Layout.row: 0
                            Layout.column: composerGrid.expanded ? 0 : 1
                            Layout.columnSpan: composerGrid.expanded ? 4 : 1
                            Layout.fillWidth: true
                            Layout.maximumHeight: 160
                            Layout.alignment: Qt.AlignVCenter
                            TextArea {
                                id: input
                                objectName: "input"
                                // Corto, para que quepa en la fila: un texto de ayuda que se
                                // parta también hace crecer la caja.
                                placeholderText: qsTr("Write a message")
                                ToolTip.text: qsTr("Enter sends, Shift+Enter adds a line.")
                                ToolTip.visible: inputHover.hovered && text === ""
                                ToolTip.delay: 1200
                                HoverHandler { id: inputHover }
                                placeholderTextColor: Theme.textDim
                                wrapMode: TextEdit.Wrap
                                font.pixelSize: 15
                                color: Theme.text
                                selectionColor: Theme.accent
                                selectedTextColor: Theme.accentText
                                background: null
                                leftPadding: composerGrid.expanded ? 6 : 2
                                enabled: chat.state === ChatSession.Ready || chat.state === ChatSession.Generating
                                Keys.onReturnPressed: event => {
                                    if (event.modifiers & Qt.ShiftModifier) event.accepted = false
                                    else window.submit()
                                }
                                Keys.onEnterPressed: window.submit()
                            }
                        }

                        Item {
                            visible: composerGrid.expanded
                            Layout.row: 1
                            Layout.column: 1
                            Layout.fillWidth: true
                        }

                        AbstractButton {
                            id: thinkingButton
                            objectName: "thinking"
                            Layout.row: composerGrid.expanded ? 1 : 0
                            Layout.column: 2
                            Layout.alignment: Qt.AlignVCenter
                            // Solo con un modelo que piensa: lo anuncia el motor.
                            visible: chat.canThink
                            // Una píldora con el cerebro y el nivel elegido; apagado,
                            // el cerebro solo en un círculo.
                            readonly property bool on: settings.thinking > 0
                            readonly property string hint: qsTr("Thinking: %1").arg(window.thinkingLevels[settings.thinking])
                            text: on ? window.capitalized(window.thinkingLevels[settings.thinking]) : ""
                            implicitHeight: 32
                            implicitWidth: on ? pillContent.implicitWidth + 24 : 32
                            Accessible.name: hint
                            ToolTip.text: hint + ". " + qsTr("How much the model reasons before it answers")
                            ToolTip.visible: hovered && !thinkingMenu.visible
                            ToolTip.delay: 600
                            onClicked: thinkingMenu.visible ? thinkingMenu.close()
                                                            : thinkingMenu.open()
                            background: Rectangle {
                                radius: height / 2
                                color: thinkingButton.hovered || thinkingMenu.visible ? Theme.surfaceHover : Theme.window
                            }
                            contentItem: Item {
                                Row {
                                    id: pillContent
                                    anchors.centerIn: parent
                                    spacing: 7
                                    BrainIcon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        tone: thinkingButton.on ? Theme.accent : Theme.textMuted
                                    }
                                    Label {
                                        objectName: "thinkingLevel"
                                        visible: thinkingButton.on
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: thinkingButton.text
                                        font.pixelSize: Theme.fontSmall
                                        color: Theme.accent
                                    }
                                }
                            }
                            PopupCard {
                                id: thinkingMenu
                                objectName: "thinkingMenu"
                                x: thinkingButton.width - implicitWidth
                                y: -implicitHeight - 8
                                ColumnLayout {
                                    spacing: 2
                                    Label {
                                        Layout.leftMargin: 10
                                        Layout.topMargin: 4
                                        Layout.bottomMargin: 2
                                        text: qsTr("Thinking before answering")
                                        font.pixelSize: Theme.fontSmall
                                        color: Theme.textDim
                                    }
                                    Repeater {
                                        model: window.thinkingChoices
                                        ChoiceRow {
                                            required property var modelData
                                            required property int index
                                            objectName: "thinkingChoice"
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            detail: modelData.detail
                                            chosen: settings.thinking === index
                                            onClicked: {
                                                settings.thinking = index
                                                thinkingMenu.close()
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Row {
                            id: sendCell
                            Layout.row: composerGrid.expanded ? 1 : 0
                            Layout.column: 3
                            Layout.alignment: Qt.AlignVCenter
                            HxButton {
                                objectName: "send"
                                visible: chat.state !== ChatSession.Generating
                                kind: "accent"
                                text: qsTr("Send")
                                enabled: chat.state === ChatSession.Ready
                                         && (input.text.trim() !== "" || window.attachedImages.length > 0
                                             || window.attachedDocuments.length > 0)
                                onClicked: window.submit()
                            }
                            HxButton {
                                objectName: "stop"
                                visible: chat.state === ChatSession.Generating
                                text: qsTr("Stop")
                                onClicked: chat.stop()
                            }
                        }
                    }
                }
            }
        }
    }

    // El visor: la imagen en grande sobre el chat, con guardar, abrir fuera y
    // cerrar. Escape o un clic fuera de la imagen lo cierran.
    Popup {
        id: imageViewer
        objectName: "imageViewer"
        property var image: null
        parent: Overlay.overlay
        x: 0
        y: 0
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0
        modal: true
        focus: true
        padding: 0
        closePolicy: Popup.CloseOnEscape
        Overlay.modal: Item {}
        background: Rectangle { color: Qt.rgba(0, 0, 0, 0.9) }
        contentItem: Item {
            MouseArea {
                anchors.fill: parent
                onClicked: imageViewer.close()
            }
            // Con fondo transparente, cuadros detrás de la imagen.
            Canvas {
                objectName: "viewerChecker"
                x: viewerImage.x + (viewerImage.width - viewerImage.paintedWidth) / 2
                y: viewerImage.y + (viewerImage.height - viewerImage.paintedHeight) / 2
                width: viewerImage.paintedWidth
                height: viewerImage.paintedHeight
                visible: imageViewer.image !== null && imageViewer.image.transparent === true
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    const side = 16
                    for (let y = 0; y < height; y += side)
                        for (let x = 0; x < width; x += side) {
                            ctx.fillStyle = ((x + y) / side) % 2 === 0 ? "#4a4a4a" : "#3a3a3a"
                            ctx.fillRect(x, y, side, side)
                        }
                }
            }
            Image {
                id: viewerImage
                objectName: "viewerImage"
                anchors.fill: parent
                anchors.margins: 56
                source: imageViewer.image ? imageViewer.image.url : ""
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
                // Un clic sobre la imagen no la cierra.
                MouseArea {
                    anchors.centerIn: parent
                    width: viewerImage.paintedWidth
                    height: viewerImage.paintedHeight
                }
            }
            Row {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 12
                spacing: 4
                PictureButton {
                    objectName: "viewerSave"
                    icon: "download"
                    hint: qsTr("Save the image where you choose")
                    onClicked: window.askToSaveImage(imageViewer.image)
                }
                PictureButton {
                    objectName: "viewerOpen"
                    icon: "external-link"
                    hint: qsTr("Open with the system viewer")
                    onClicked: Qt.openUrlExternally(imageViewer.image.url)
                }
                PictureButton {
                    objectName: "viewerClose"
                    icon: "x"
                    hint: qsTr("Close")
                    onClicked: imageViewer.close()
                }
            }
        }
    }

    // Con la barra plegada, el botón que la devuelve queda en la esquina.
    SidebarButton {
        objectName: "openSidebar"
        visible: !window.sidebarOpen && !window.showSettings
        x: 10
        y: 4
        hint: qsTr("Show the sidebar")
        onClicked: window.sidebarOpen = true
    }
    // Y a su lado, conversación nueva, solo con el icono.
    HxButton {
        id: newConversationFolded
        objectName: "newConversationFolded"
        visible: !window.sidebarOpen && !window.showSettings
        x: 10 + 34 + 4
        y: 4
        kind: "quiet"
        padding: 7
        leftPadding: 8
        rightPadding: 8
        hint: qsTr("New conversation")
        enabled: chat.state === ChatSession.Ready
        onClicked: chat.newConversation()
        contentItem: Item {
            implicitWidth: 18
            implicitHeight: 18
            HxIcon {
                anchors.centerIn: parent
                name: "plus"
                size: 18
                tone: newConversationFolded.enabled ? Theme.text : Theme.textDim
            }
        }
    }
}
