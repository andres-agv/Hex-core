import QtCore
import QtQuick
import QtQuick.Dialogs
import HexCore.Backend

// Guardar y abrir lo que sale en la conversación: una página o un PDF de la
// web, un documento o una imagen que creó el modelo, un bloque de código. La
// persona elige dónde con el diálogo del sistema. Lleva la cuenta de cómo
// acabó cada descarga (`downloadNotes`) y de dónde quedó (`savedFiles`), que
// se enseñan debajo de lo descargado. Hay una para toda la ventana.
Item {
    id: actions
    required property ChatSession chat
    // Cómo acabó la descarga de cada dirección pedida en esta sesión.
    property var downloadNotes: ({})
    // Dónde se guardó cada archivo descargado en esta sesión, por su dirección.
    property var savedFiles: ({})
    // Enseñar un fichero del equipo en el panel lateral.
    signal showRequested(string path)

    // Abre un fichero del equipo: en el panel lateral si se sabe enseñar ahí
    // y, si no, con el programa que tenga el equipo.
    function open(path) {
        if (FilePreview.kind(path) !== "none")
            showRequested(path)
        else
            Qt.openUrlExternally(Helpers.localFile(path))
    }

    // Guardar una fuente: la persona elige dónde.
    // `name`, si se sabe, es el nombre que propone el diálogo; si no, el de la dirección.
    function askToSave(url, name) {
        saveDialog.sourceUrl = url
        saveDialog.document = null
        saveDialog.image = false
        saveDialog.currentFolder = StandardPaths.writableLocation(StandardPaths.DownloadLocation)
        saveDialog.selectedFile = saveDialog.currentFolder + "/"
                + encodeURIComponent((name || Helpers.fileName(url.split("?")[0])).replace(/[\\/:*?"<>|]/g, "_"))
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
    function askToSaveImage(picture) {
        saveDialog.sourceUrl = picture.url
        saveDialog.document = null
        saveDialog.image = true
        saveDialog.currentFolder = StandardPaths.writableLocation(StandardPaths.PicturesLocation)
        saveDialog.selectedFile = saveDialog.currentFolder + "/" + encodeURIComponent(qsTr("image") + "-" + picture.seed + ".png")
        saveDialog.open()
    }

    // Verlo sin guardarlo: se escribe en una carpeta temporal y se abre en el
    // panel lateral (un Word, con el programa que tenga el equipo).
    function viewDocument(file) {
        const path = chat.previewDocument(file)
        if (path !== "") {
            open(path)
            return
        }
        const notes = Object.assign({}, downloadNotes)
        notes[file.url] = qsTr("Could not open the document")
        downloadNotes = notes
    }

    // Guardar un bloque de código (un `CodeBlock`): la persona elige dónde; se
    // propone un nombre con la extensión de su lenguaje. Lo que pasó se dice en
    // el bloque.
    function askToSaveCode(block) {
        codeSaveDialog.block = block
        codeSaveDialog.code = block.piece.text
        codeSaveDialog.selectedFile = codeSaveDialog.currentFolder + "/code." + Markdown.suffix(block.piece.language || "")
        codeSaveDialog.open()
    }

    Connections {
        target: actions.chat
        function onSourceSaved(url, path, error) {
            if (error === "") {
                const saved = Object.assign({}, actions.savedFiles)
                saved[url] = path
                actions.savedFiles = saved
            }
            const notes = Object.assign({}, actions.downloadNotes)
            notes[url] = error === "" ? qsTr("Saved to %1").arg(path)
                       : url.startsWith("document:") || url.startsWith("file:") ? qsTr("Could not save: %1").arg(error)
                       : qsTr("Could not download: %1").arg(error)
            actions.downloadNotes = notes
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
        onAccepted: image ? actions.chat.saveImage(sourceUrl, selectedFile)
                    : document ? actions.chat.saveDocument(document, selectedFile) : actions.chat.saveSource(sourceUrl, selectedFile)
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
}
