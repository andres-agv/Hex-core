import QtQuick
import QtQuick.Controls
import HexCore.Backend

// La bienvenida del primer arranque, encima de toda la ventana: la intro de
// Héctor y luego cuatro pasos partidos en ángulo, la historia a la izquierda y
// lo que se elige a la derecha.
//
// Sale sola una vez, cuando Hex no tiene motor ni modelo y no se ha hecho
// (`setup/done`); la ventana la abre con `open(false)`. Mientras tanto se baja el
// motor y, en cuanto se elige, el modelo; se puede entrar sin que acaben. Si se
// cierra a medias, vuelve en el paso donde se quedó (`setup/step`). Desde Ajustes
// › Actualizaciones se vuelve a ver con `open(true)`: con lo elegido de ahora y
// sin cambiar nada que la persona no cambie.
Rectangle {
    id: welcome
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engines
    signal finished()

    property bool replay: false
    property string stage: "intro"
    property int step: 0
    // La variante del catálogo elegida en el paso del modelo.
    property string modelKey: ""
    // El motor se pide una sola vez por apertura: si falla, se reintenta en Ajustes.
    property bool engineAsked: false

    visible: false
    color: Theme.window
    // Que nada de debajo reciba el ratón.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    function open(again) {
        replay = again
        stage = "intro"
        step = again ? 0 : settings.setupStep
        engineAsked = false
        modelKey = ""
        // Una descarga de modelo que se quedó a medias (Hex se cerró en la
        // bienvenida): se retoma y vuelve a contar como la elegida.
        for (const m of models.catalog)
            for (const v of m.variants)
                if (Helpers.converses(m.kind) && (v.state === "paused" || v.state === "downloading") && modelKey === "") {
                    modelKey = v.key
                    if (v.state === "paused" && !again)
                        models.download(v.key)
                }
        if (models.catalogState === "idle" && settings.catalogUrl !== "")
            models.refreshCatalog()
        askEngine()
        steps.opacity = 0
        introView.opacity = 1
        opacity = 1
        visible = true
        introView.play()
    }

    // Sin motor elegido: mira el publicado y lo baja (o retoma la descarga).
    function askEngine() {
        if (settings.runtimePath !== "" || engines.folder === "")
            return
        if (engines.manifestState === "idle" && settings.engineManifest !== "") {
            engines.refreshInstalled()
            engines.check()
            return
        }
        if (engines.manifestState === "ready" && !engineAsked
                && engines.state !== "downloading" && engines.state !== "verifying" && engines.state !== "installed") {
            engineAsked = true
            engines.install()
        }
    }
    Connections {
        target: welcome.engines
        enabled: welcome.visible
        function onChanged() { welcome.askEngine() }
    }
    // El modelo elegido, en cuanto acaba de bajar, pasa a ser el de chat (si no
    // había ninguno lo hace también la aplicación, aunque la bienvenida ya se haya cerrado).
    Connections {
        target: welcome.models
        function onDownloaded(key, path) {
            if (key === welcome.modelKey)
                welcome.settings.setEngine(welcome.settings.runtimePath, path, welcome.settings.contextTokens)
        }
    }

    function goTo(n) {
        step = Math.max(0, Math.min(3, n))
        if (!replay)
            settings.setupStep = step
    }
    function finish() {
        if (!replay) {
            settings.setupDone = true
            settings.setupStep = 0
        }
        leave.start()
    }

    SequentialAnimation {
        id: toSteps
        NumberAnimation { target: introView; property: "opacity"; to: 0; duration: 350 }
        ScriptAction { script: welcome.stage = "steps" }
        NumberAnimation { target: steps; property: "opacity"; to: 1; duration: 400 }
    }
    SequentialAnimation {
        id: leave
        NumberAnimation { target: welcome; property: "opacity"; to: 0; duration: 350 }
        ScriptAction {
            script: {
                welcome.visible = false
                welcome.finished()
            }
        }
    }

    WelcomeIntro {
        id: introView
        objectName: "welcomeIntro"
        anchors.fill: parent
        visible: welcome.stage === "intro"
        onStartRequested: toSteps.start()
    }

    Item {
        id: steps
        objectName: "welcomeSteps"
        anchors.fill: parent
        visible: welcome.stage === "steps"
        WelcomeStory {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: parent.width * 0.47
            step: welcome.step
        }
        WelcomeSteps {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: parent.width * 0.6
            settings: welcome.settings
            models: welcome.models
            engines: welcome.engines
            step: welcome.step
            modelKey: welcome.modelKey
            onBackRequested: welcome.goTo(welcome.step - 1)
            onNextRequested: welcome.step === 3 ? welcome.finish() : welcome.goTo(welcome.step + 1)
            onModelChosen: key => welcome.modelKey = key
        }
    }

    // Lo que baja, en la esquina; en el último paso va dentro, a lo ancho.
    WelcomeDownloads {
        objectName: "welcomeDownloads"
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 16
        settings: welcome.settings
        models: welcome.models
        engines: welcome.engines
        modelKey: welcome.modelKey
        opacity: !welcome.replay && (welcome.stage === "intro" ? introView.time > 1.5 : welcome.step < 3) ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 500 } }
    }
}
