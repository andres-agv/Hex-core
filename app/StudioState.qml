import QtQuick
import HexCore.Backend

// El Estudio en esta ventana: si se ve, qué se está mirando y con qué modelo se
// generaría. No pinta nada: lo usan `StudioView`, `StudioList` y `StudioHeader`.
// Lo que se pide y lo hecho lo lleva `service` (el núcleo).
QtObject {
    id: state
    required property Studio service
    required property ChatSession chat
    required property AppSettings settings
    required property ModelLibrary models
    // El motor de otro equipo; null si no lo hay.
    property EngineLink engineLink: null
    // El nombre de un modelo por la ruta de su fichero.
    property var nameOf: path => path

    property bool open: false
    // «image» o «video»: lo que eligió la persona; si no, video si hay con qué.
    property string pickedKind: ""
    readonly property string kind: pickedKind !== "" ? pickedKind
        : settings.studioVideoModel !== "" || choicesOf("video").length > 0 ? "video" : "image"

    // En una ventana estrecha solo cabe una mitad: el formulario o el resultado.
    property bool editing: true
    // Lo que se mira: una petición (0, ninguna) y uno de sus resultados.
    property double requestId: 0
    property double resultId: 0
    readonly property var request: service.requests.find(r => r.id === requestId) || null
    // El elegido; si no, el que se está haciendo o el primero.
    readonly property var result: {
        if (request === null)
            return null
        const all = request.results
        return all.find(r => r.id === resultId) || all.find(r => r.state === "running") || all[0] || null
    }

    // El chat o el agente están respondiendo: la tarjeta es suya y aquí no se
    // genera hasta que acaben.
    readonly property bool chatBusy: chat.state === ChatSession.Generating || chat.waiting || chat.imageWorking

    // Llenar el formulario con una petición (`values`, como `form`), y vaciarlo.
    signal fillRequested(string kind, var values)
    signal clearRequested()
    // Animar una escena: el formulario del video, ya con ella, y a generar.
    signal animateRequested(var values)
    // Quieren ver qué modelos de ese tipo hay para bajar.
    signal catalogRequested(string kind)
    onFillRequested: editing = true
    // Quieren borrar una petición entera (`resultId` 0) o un resultado.
    signal deleteRequested(double requestId, double resultId)

    function show(request, result) {
        requestId = request
        resultId = result || 0
        editing = request === 0
    }
    function startNew() {
        show(0, 0)
        clearRequested()
    }

    // Los modelos de ese tipo que hay: `{ path, label }`. Con el motor de otro
    // equipo, los de aquel, por el nombre del fichero.
    function choicesOf(kind) {
        return settings.remoteEngine
            ? (engineLink ? engineLink.models.filter(m => m.kind === kind).map(m => ({ path: m.file, label: nameOf(m.file) })) : [])
            : models.installed.filter(m => m.kind === kind).map(m => ({ path: m.path, label: nameOf(m.path) }))
    }
    // El que se usará: el último elegido aquí (el de imagen, si no, el del
    // chat) y, si no está, el primero que haya.
    function modelFor(kind) {
        const file = path => String(path).split(/[\\/]/).pop().toLowerCase()
        const saved = kind === "video" ? settings.studioVideoModel
                                       : settings.studioImageModel || settings.activeImageModel
        const choices = choicesOf(kind)
        const same = saved === "" ? undefined : choices.find(m => file(m.path) === file(saved))
        if (same)
            return same.path
        // Elegido a mano, fuera de la carpeta de modelos.
        if (!settings.remoteEngine && /[\\/]/.test(saved))
            return saved
        return choices.length > 0 ? choices[0].path : ""
    }
    function chooseModel(path) {
        if (kind === "video")
            settings.studioVideoModel = path
        else
            settings.studioImageModel = path
    }
    readonly property string model: modelFor(kind)
    // El de video con el que se puede partir de una foto: el elegido o, si solo
    // lee texto, otro de los que hay. Vacío si ninguno (o no se sabe aún).
    readonly property string photoModel: {
        service.learning
        service.pending
        const able = path => path !== "" && service.capabilities("video", path).firstFrame === true
        const chosen = modelFor("video")
        const other = able(chosen) ? undefined : choicesOf("video").find(m => able(m.path))
        return able(chosen) ? chosen : other ? other.path : ""
    }
    // El de imagen con el que se lleva una foto a otra escena: el elegido o, si solo
    // lee texto, otro de los que hay. Vacío si ninguno (o no se sabe aún).
    readonly property string sceneModel: {
        service.learning
        service.pending
        const able = path => {
            const caps = path !== "" ? service.capabilities("image", path) : {}
            // Con el motor de otro equipo no se mira antes: se prueba.
            return caps.known ? caps.scenes === true : path !== "" && settings.remoteEngine
        }
        const chosen = modelFor("image")
        const other = able(chosen) ? undefined : choicesOf("image").find(m => able(m.path))
        return able(chosen) ? chosen : other ? other.path : ""
    }
    // Hay una foto puesta: si el elegido no sabe partir de ella, el que sí.
    function usePhotoModel() {
        if (photoModel !== "" && photoModel !== modelFor("video"))
            settings.studioVideoModel = photoModel
    }
    // Lo que admite el elegido se mira en cuanto se ve el formulario, para ofrecerlo
    // antes de generar. Si el chat tiene la tarjeta, cuando acabe.
    function learn() {
        if (!open)
            return
        service.learn(kind, model)
        // Y los de video, de uno en uno: para saber si alguno parte de una foto. Si
        // el elegido no se pudo abrir, no: se perdería el porqué.
        if (service.learnError === "")
            [modelFor("video"), ...choicesOf("video").map(m => m.path)].forEach(path => service.learn("video", path))
        // Para un video, además, los de imagen: con cuál se hace una escena.
        if (service.learnError === "" && kind === "video" && photoModel !== "")
            [modelFor("image"), ...choicesOf("image").map(m => m.path)].forEach(path => service.learn("image", path))
    }
    onOpenChanged: learn()
    // También al elegir o bajar otro de cualquiera de los dos tipos.
    readonly property string lookable: ["image", "video"]
        .map(kind => [modelFor(kind), ...choicesOf(kind).map(m => m.path)].join("\n")).join("\n")
    onLookableChanged: learn()
    onModelChanged: learn()
    readonly property Connections _learning: Connections {
        target: state.service
        function onLearned() { state.learn() }
        function onWorkingChanged() { state.learn() }
    }
    readonly property Connections _chatFree: Connections {
        target: state.chat
        function onStateChanged() { state.learn() }
        function onWaitingChanged() { state.learn() }
    }
    // El nombre del modelo que está trabajando.
    readonly property string workingModel: {
        const request = service.requests.find(r => r.id === service.current.request)
        return request ? nameOf(request.modelPath) : ""
    }

    // Lo que está haciendo, en palabras, y cuánto lleva (0 a 1; -1 si no se sabe).
    readonly property string progressText: {
        const now = service.current
        switch (now.phase) {
        case "card": return qsTr("Freeing the graphics card…")
        case "load":
            return now.fraction > 0 ? qsTr("Loading the model… %1 %").arg(Math.floor(100 * now.fraction)) : qsTr("Loading the model…")
        case "photo": return qsTr("Preparing the photo…")
        case "encode": return qsTr("Reading the description…")
        case "denoise":
            return qsTr("Step %1 of %2").arg(now.step).arg(now.steps)
                + (now.left >= 90 ? " · " + qsTr("about %1 min left").arg(Math.round(now.left / 60))
                 : now.left >= 0 ? " · " + qsTr("about %1 s left").arg(Math.max(1, now.left)) : "")
        case "decode": return now.kind === "video" ? qsTr("Finishing the video…") : qsTr("Finishing the picture…")
        case "mux": return qsTr("Writing the video…")
        case "stop": return qsTr("Stopping…")
        }
        return now.phase ? qsTr("Working…") : ""
    }
    readonly property real progress: service.current.phase ? service.current.done : -1

    // Un resultado que aún no está, en palabras.
    function stateText(result) {
        switch (result.state) {
        case "running": return progressText
        case "pending":
            return service.paused ? qsTr("Paused") : service.waitingForCard ? qsTr("Waiting for the graphics card") : qsTr("In the queue")
        case "failed": return qsTr("Failed")
        case "stopped": return qsTr("Stopped")
        }
        return ""
    }
    // Lo que dura un video: «5 s», «2,5 s». Lleva un fotograma de más, el del final.
    function duration(result) {
        return result.fps > 0 ? qsTr("%1 s").arg(Helpers.number(Math.round(10 * (result.frames - 1) / result.fps) / 10)) : ""
    }
}
