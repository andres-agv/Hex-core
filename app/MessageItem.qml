import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import HexCore.Backend

// Un mensaje de la conversación. Lo de la persona va a la derecha, en una
// burbuja; lo del modelo, suelto y a todo el ancho de la columna, con el
// logo de Hex en el margen: lo que pensó, las imágenes que creó, lo que
// usó, las páginas que leyó, la respuesta, los archivos que ofrece y Copiar.
Item {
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
    // Las tarjetas que dejan las herramientas encima de la respuesta (el tiempo).
    required property var cards
    required property var generated
    required property var toolsUsed
    // Los comandos que ejecutó (`run_command`), con su salida.
    required property var commands
    // La memoria guardó algo de este mensaje: un disquete al lado.
    required property bool remembered
    // Hay una imagen creándose: su recuadro ya dice qué se está haciendo.
    readonly property bool drawing: generated.some(g => g.pending === true)
    required property string thinking
    required property int index
    // El ancho de la columna de lectura.
    property real column: 0
    // Es el mensaje que el modelo está escribiendo ahora.
    property bool generating: false
    // Quien guarda y abre los archivos, y sabe cómo acabó cada descarga.
    required property FileActions fileActions
    // Pide abrir en grande una imagen creada.
    signal imageOpened(var picture)
    // «Búsqueda web ×2 · Página leída ×3 · Imagen creada · 14 s»
    function toolsUsedText(tools) {
        const names = {
            "web_search": qsTr("Web search"),
            "web_read": qsTr("Page read"),
            "weather": qsTr("Weather"),
            "web_download": qsTr("File offered"),
            "web_open": qsTr("Page opened"),
            "show_file": qsTr("File opened"),
            "create_document": qsTr("Document created"),
            "read_document": qsTr("Document read"),
            "create_image": qsTr("Image created"),
            "disk_overview": qsTr("Drives seen"),
            "folder_sizes": qsTr("Folder measured"),
            "find_files": qsTr("File search"),
            "find_duplicates": qsTr("Identical files"),
            "cleanup_candidates": qsTr("What could be cleaned"),
            "move_to_trash": qsTr("Sent to the recycle bin"),
            "delete_permanently": qsTr("Deleted for good"),
            "empty_recycle_bin": qsTr("Recycle bin emptied"),
            "move_items": qsTr("Moved"),
            "close_programs": qsTr("Programs closed"),
            "open_program": qsTr("Program opened"),
            "list_programs": qsTr("Programs listed"),
            "system_status": qsTr("Computer measured"),
            "run_command": qsTr("Command run"),
            "search_programs": qsTr("Programs searched"),
            "program_details": qsTr("Program card read"),
            "install_program": qsTr("Program installed"),
            "github_release": qsTr("GitHub looked at"),
            "download_file": qsTr("File downloaded"),
            "create_folder": qsTr("Folder created"),
            "read_text_file": qsTr("File read"),
            "search_in_files": qsTr("Searched inside files"),
            "create_file": qsTr("File created")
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

    function noteText(note) {
        switch (note) {
        case "": return ""
        case "cancelled": return qsTr("Stopped.")
        case "interrupted": return qsTr("Interrupted: Hex closed before the answer was finished.")
        case "max_tokens": return qsTr("Cut off: it reached the answer length limit.")
        case "context_full": return qsTr("Cut off: the context is full.")
        }
        return qsTr("Error: %1").arg(note)
    }

    // Un trozo de texto de la respuesta y un bloque de código, para el Loader.
    Component {
        id: textPiece
        AnswerText {
            fileActions: entry.fileActions
            piece: parent ? parent.piece : ({})
        }
    }
    Component {
        id: codePiece
        CodeBlock {
            piece: parent ? parent.piece : ({})
            maxWidth: parent ? parent.maxWidth : 0
            onSaveRequested: block => entry.fileActions.askToSaveCode(block)
        }
    }

    // En píxeles enteros: con medios píxeles el texto de debajo se pinta
    // entre dos filas y salen rayas finas.
    height: Math.ceil(body.height)

    // El logo de Hex, suelto y en gris, en el margen izquierdo de la columna;
    // solo si hay sitio para él fuera de ella.
    Item {
        objectName: "answerAvatar"
        visible: entry.role !== "user" && body.x >= width + 14
        x: body.x - width - 14
        y: 0
        width: 30
        height: 30
        Image {
            id: avatarLogo
            anchors.centerIn: parent
            width: 20
            height: 20
            source: "assets/hex-logo.png"
            sourceSize.width: 64
            sourceSize.height: 64
            smooth: true
            mipmap: true
            visible: false
        }
        MultiEffect {
            anchors.fill: avatarLogo
            source: avatarLogo
            colorization: 1
            colorizationColor: Theme.textSoft
        }
    }

    Column {
        id: body
        width: entry.column
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 6

        readonly property bool mine: entry.role === "user"
        // Lo que dijo antes de pedir la imagen, o de ofrecer un archivo, va
        // encima de ella (o de su ficha) y la respuesta final debajo: cada
        // una guarda cuánto texto había ya («said»). Sin nada de eso, o en
        // las antiguas, todo va debajo.
        readonly property int imageLead: {
            const first = mine ? null : entry.generated[0]
            const said = first && first.said ? first.said : 0
            return said > 0 && said <= entry.text.length ? said : 0
        }
        readonly property int fileLead: {
            const first = mine ? null : entry.files[0]
            const said = first && first.said ? first.said : 0
            return said > 0 && said <= entry.text.length ? said : 0
        }
        readonly property int lead: imageLead > 0 ? imageLead : fileLead
        // Las fichas van tras lo dicho antes si fue ahí donde se ofrecieron.
        readonly property bool filesInline: fileLead > 0 && fileLead === lead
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
        ThinkingBlock {
            visible: !body.mine && entry.thinking !== ""
            width: parent.width
            text: entry.thinking
            busy: entry.generating && entry.text === ""
        }
        // Antes de que salga nada (está leyendo la conversación): el logo de
        // Hex girando. En cuanto razona, escribe o usa algo, lo dice eso.
        Row {
            id: reading
            objectName: "answerReading"
            // Sigue hasta que se pinta el primer trozo (no la primera letra: el
            // texto se pinta a ratos), para que la respuesta no encoja entre medias.
            visible: !body.mine && entry.generating && answer.pieces.length === 0 && entry.thinking === ""
                     && entry.activity === "" && !entry.drawing
            spacing: 8
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: 16
                height: 16
                Image {
                    id: readingLogo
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
                    source: readingLogo
                    colorization: 1
                    colorizationColor: Theme.accent
                }
                RotationAnimation on rotation {
                    running: reading.visible
                    from: 0
                    to: 360
                    duration: 2400
                    loops: Animation.Infinite
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Reading…")
                font.pixelSize: Theme.fontSmall + 1
                color: Theme.textSoft
            }
        }
        UserBubble {
            objectName: "userBubble"
            visible: body.mine && entry.text !== ""
            anchors.right: parent.right
            maxWidth: Math.round(body.width * 0.8)
            text: body.mine ? entry.text : ""
            remembered: entry.remembered
        }
        // Lo dicho antes de la imagen, con el mismo Markdown que la respuesta.
        Column {
            id: leadText
            objectName: "leadText"
            readonly property var pieces: body.lead > 0
                ? Markdown.pieces(entry.text.slice(0, body.lead).trim(), Theme.light, String(Theme.accent)) : []
            visible: pieces.length > 0
            width: parent.width
            spacing: 12
            Repeater {
                model: leadText.pieces.length
                Loader {
                    required property int index
                    readonly property var piece: leadText.pieces[index] || ({})
                    readonly property real maxWidth: leadText.width
                    width: piece.code ? implicitWidth : leadText.width
                    x: piece.code ? Math.round((leadText.width - width) / 2) : 0
                    sourceComponent: piece.code ? codePiece : textPiece
                }
            }
        }
        // Lo que usó para responder, cuando ya ha terminado: queda con la
        // respuesta, también al reabrir la conversación.
        Row {
            objectName: "toolsUsed"
            visible: !body.mine && !entry.generating && entry.activity === "" && toolsUsedText.text !== ""
            spacing: 6
            bottomPadding: 4
            HxIcon {
                anchors.verticalCenter: parent.verticalCenter
                name: "wrench"
                size: 12
                tone: Theme.textMuted
            }
            Label {
                id: toolsUsedText
                objectName: "toolsUsedText"
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, body.width - 20)
                elide: Text.ElideRight
                font.pixelSize: Theme.fontSmall
                color: Theme.textMuted
                text: entry.toolsUsedText(entry.toolsUsed)
            }
        }
        // Los comandos que ejecutó, en orden: se ven ya mientras sigue.
        CommandsBlock {
            visible: !body.mine && entry.commands.length > 0
            commands: entry.commands
        }
        // La búsqueda en la web, encima de la respuesta: mientras se
        // busca y se lee, lo que se está haciendo; después, cuántas
        // páginas se visitaron. Pulsarlo las despliega: cada una se abre
        // en el navegador, y un PDF se puede guardar.
        SourcesBlock {
            id: webBlock
            visible: !body.mine && ((webBlock.working && !entry.drawing) || webBlock.count > 0)
            activity: entry.activity
            activityKind: entry.activityKind
            sources: entry.sources
            fileActions: entry.fileActions
        }
        // El tiempo, encima de lo que contesta.
        Repeater {
            model: body.mine ? [] : entry.cards.filter(c => c.kind === "weather")
            WeatherCard {
                required property var modelData
                weather: modelData
                width: Math.min(implicitWidth, body.width)
            }
        }
        // La imagen que se está creando: un recuadro de su mismo tamaño
        // con el logo de Hex girando, lo que se está haciendo y el tanto
        // por ciento en una esquina. Va fuera de la lista de imágenes para
        // que el progreso no lo rehaga (y no se reinicie el giro).
        ImageInProgress {
            job: entry.generated.find(g => g.pending === true) || null
            visible: !body.mine && job !== null
            activity: entry.activity
            maxWidth: body.width
        }
        // Las imágenes que creó el modelo, entre lo que dijo antes de pedirlas y lo
        // que escribió después: cada una
        // con lo que se usó para hacerla, plegado, y para guardarla. Con
        // las esquinas redondeadas; pulsarla la abre entera con el visor.
        Repeater {
            model: body.mine ? [] : entry.generated.filter(g => g.pending !== true)
            GeneratedImage {
                columnWidth: body.width
                fileActions: entry.fileActions
                onOpened: picture => entry.imageOpened(picture)
            }
        }
        // Los archivos ofrecidos tras lo que dijo antes de ofrecerlos.
        Loader {
            active: !body.mine && entry.files.length > 0 && body.filesInline
            visible: active
            width: parent.width
            sourceComponent: offeredFilesBlock
        }
        // El modelo escribe en Markdown: negritas, listas, código.
        // Se pinta a trozos: el texto, y cada bloque de código en
        // su recuadro, con sus colores y para copiarlo o guardarlo.
        Column {
            id: answer
            objectName: "answerText"
            readonly property string source: body.lead > 0 ? entry.text.slice(body.lead).trim() : entry.text
            // Mientras llega, se pinta lo que había hace como mucho 50 ms: con
            // un repintado por letra, una respuesta larga con código iba a
            // tirones (cada vez se rehace el texto entero).
            property string shown: ""
            onSourceChanged: if (entry.generating && !repaint.running) repaint.start()
            Component.onCompleted: shown = source
            Timer {
                id: repaint
                interval: 50
                onTriggered: answer.shown = answer.source
            }
            readonly property var pieces: body.mine ? []
                : Markdown.pieces(entry.generating ? Markdown.settled(answer.shown) : answer.source,
                                  Theme.light, String(Theme.accent),
                                  // Solo mientras llega texto: con una herramienta en
                                  // marcha no llega nada y el final se quedaría a medio ver.
                                  entry.generating && entry.activity === "" ? String(Theme.text) : "")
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
        // Los archivos ofrecidos, debajo de la respuesta (si no fueron tras lo
        // dicho antes: entonces van arriba, con las imágenes).
        Loader {
            active: !body.mine && entry.files.length > 0 && !body.filesInline
            visible: active
            width: parent.width
            sourceComponent: offeredFilesBlock
        }
        Label {
            visible: entry.note !== ""
            text: entry.noteText(entry.note)
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
            wrapMode: Text.Wrap
            width: parent.width
        }
        // Copiar la respuesta entera, en Markdown, cuando ha terminado.
        AbstractButton {
            id: copyAnswer
            objectName: "copyAnswer"
            property bool copied: false
            visible: !body.mine && !entry.generating && entry.text.trim() !== ""
            implicitWidth: 30
            implicitHeight: 30
            x: -6
            text: copied ? qsTr("Copied") : qsTr("Copy the answer")
            Accessible.name: text
            ToolTip.text: text
            ToolTip.visible: hovered
            ToolTip.delay: 500
            onClicked: {
                Markdown.copy(entry.text)
                copied = true
                copiedTimer.restart()
            }
            Timer {
                id: copiedTimer
                interval: 1500
                onTriggered: copyAnswer.copied = false
            }
            background: Rectangle {
                radius: Theme.radius
                color: copyAnswer.hovered ? Theme.surface : "transparent"
            }
            contentItem: Item {
                HxIcon {
                    anchors.centerIn: parent
                    name: copyAnswer.copied ? "check" : "copy"
                    size: 15
                    tone: copyAnswer.copied ? Theme.accent : copyAnswer.hovered ? Theme.text : Theme.textDim
                }
            }
        }
    }
    // Las fichas de los archivos que el modelo le ofrece.
    Component {
        id: offeredFilesBlock
        Column {
            objectName: "offeredFiles"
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
                        fileActions: entry.fileActions
                    }
                    Label {
                        objectName: "downloadNote"
                        readonly property string note: entry.fileActions.downloadNotes[parent.modelData.url] || ""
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
    }
}
