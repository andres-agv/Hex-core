import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// El formulario del Estudio: qué se quiere ver, desde qué imágenes y cómo. Solo
// ofrece lo que admite el modelo elegido (`Studio.capabilities`); lo que no se
// toca lo decide él. Lo que se escribe sigue aquí al cambiar de vista.
ColumnLayout {
    id: form
    objectName: "studioForm"
    required property StudioState studio
    readonly property string kind: studio.kind
    readonly property bool video: kind === "video"
    // Lo que admite el modelo. Se aprende al elegirlo (`learn`) y al cargarlo: por
    // eso se vuelve a mirar cuando acaba y cuando cambia la lista (`pending`).
    readonly property var caps: {
        studio.service.pending
        studio.service.learning
        return studio.service.capabilities(kind, studio.model)
    }

    // ---- Lo elegido ----
    property string aspect: ""        // vacío: la forma de la imagen de partida
    property string resolution: ""
    property real seconds: 0
    property int variants: 1
    property bool transparent: false
    property string firstFrame: ""
    property string lastFrame: ""
    property string reference: ""
    property var loras: []
    readonly property bool photoMissing: video && caps.photoRequired === true && firstFrame === ""
    // Lo que sale en la foto se lleva a otra escena: antes del video se hace la imagen
    // de la que partirá, y se genera el video al animarla (`StudioResult`).
    property bool toScene: false
    readonly property bool scene: video && toScene && firstFrame !== ""
    // La imagen de partida es lo que se verá: da su forma y ya cuenta lo que hay.
    readonly property bool hasPicture: video ? firstFrame !== "" && !scene : reference !== ""
    readonly property string shownAspect: aspect !== "" ? aspect : hasPicture ? "" : video ? "16:9" : "1:1"
    readonly property string shownResolution: video
        ? ((caps.resolutions || []).indexOf(resolution) >= 0 ? resolution : caps.resolution || "")
        : (["low", "standard", "high", "max"].indexOf(resolution) >= 0 ? resolution : "standard")
    readonly property var durations: {
        const least = caps.minSeconds || 1, most = caps.maxSeconds || 5
        const out = [2, 3, 5, 8, 10].filter(s => s >= least && s <= most + 0.05)
        return out.length > 4 ? out.slice(-4) : out.length > 0 ? out : [Math.round(10 * most) / 10]
    }
    // La más cercana a la elegida o, sin elegir, a la del modelo.
    readonly property real shownSeconds: {
        const wanted = seconds > 0 ? seconds : caps.seconds || 5
        return durations.reduce((best, s) => Math.abs(s - wanted) < Math.abs(best - wanted) ? s : best, durations[0])
    }

    function number(field) {
        const value = Number(field.text.replace(",", "."))
        return field.text.trim() === "" || isNaN(value) ? -1 : value
    }
    // Lo que se manda, solo con lo que vale para este modelo.
    function values() {
        const out = { prompt: prompt.text, aspect: shownAspect, resolution: shownResolution }
        if (!caps.stepsFixed && number(steps) > 0)
            out.steps = Math.round(number(steps))
        if (/^\s*\d+\s*$/.test(seed.text))
            out.seed = seed.text.trim()
        if (video) {
            out.seconds = shownSeconds
            if (caps.maxGuidance > 0 && number(guidance) >= 0)
                out.guidance = number(guidance)
            if (caps.negative)
                out.negative = negative.text
            if (caps.firstFrame && firstFrame !== "")
                out.firstFrame = firstFrame
            if (caps.lastFrame && lastFrame !== "")
                out.lastFrame = lastFrame
            if (caps.references > 0 && reference !== "")
                out.references = [reference]
            if (caps.loras > 0 && loras.length > 0)
                out.loras = loras
            if (scene) {
                delete out.firstFrame
                delete out.lastFrame
                out.references = [firstFrame]
                out.scene = true
            }
        } else {
            if (caps.references > 0 && reference !== "")
                out.references = [reference]
            if (caps.transparent)
                out.transparent = transparent
        }
        return out
    }
    // Llena el formulario con lo de una petición. Con solo una imagen
    // («Animar»), el resto se queda como estaba.
    function fill(kind, values) {
        // Una escena es de un video, aunque lo pedido fuera una imagen.
        toScene = values.scene === true
        if (toScene)
            kind = "video"
        studio.pickedKind = kind
        firstFrame = (toScene ? values.references[0] : values.firstFrame) || ""
        if (kind === "video" && firstFrame !== "")
            studio.usePhotoModel()
        lastFrame = values.lastFrame || ""
        reference = toScene ? "" : (values.references || [])[0] || ""
        if (values.prompt !== undefined)
            loras = values.loras || []
        aspect = values.aspect || ""
        if (values.prompt === undefined) {
            prompt.forceActiveFocus()
            prompt.cursorPosition = prompt.length
            return
        }
        prompt.text = values.prompt
        resolution = values.resolution || ""
        seconds = values.seconds || 0
        steps.text = values.steps > 0 ? values.steps : ""
        guidance.text = values.guidance >= 0 ? Helpers.number(values.guidance) : ""
        seed.text = values.seed !== undefined ? values.seed : ""
        negative.text = values.negative || ""
        transparent = values.transparent === true
    }
    function submit() {
        problem.text = ""
        const id = scene ? studio.service.generate("image", studio.sceneModel, values(), variants)
                         : studio.service.generate(kind, studio.model, values(), variants)
        if (id !== 0)
            studio.show(id, 0)
    }
    Connections {
        target: form.studio
        function onFillRequested(kind, values) { form.fill(kind, values) }
        function onAnimateRequested(values) {
            form.fill("video", values)
            // Las variantes eran de la escena: de un video son minutos cada una.
            form.variants = 1
            form.submit()
        }
        function onClearRequested() {
            form.fill(form.kind, { prompt: "" })
            form.variants = 1
            problem.text = ""
            prompt.forceActiveFocus()
        }
    }
    Connections {
        target: form.studio.service
        function onRefused(why) { problem.text = why }
    }
    function pick(slot, source) {
        problem.text = ""
        const name = studio.service.importPicture(source)
        if (name === "")
            return
        form[slot] = name
        if (slot === "firstFrame")
            studio.usePhotoModel()
    }
    // Se elige uno que solo lee texto: la foto no se usaría, así que no se enseña puesta.
    Connections {
        target: form.studio
        function onModelChanged() {
            const now = form.studio.service.capabilities(form.kind, form.studio.model)
            if (form.video && now.known && !now.firstFrame)
                form.firstFrame = ""
        }
    }

    spacing: 0

    // Un número de «Avanzado»: vacío, lo que diga el modelo.
    component NumberField: ColumnLayout {
        id: field
        property alias text: input.text
        property alias placeholder: input.placeholderText
        property alias validator: input.validator
        property alias inputName: input.objectName
        property string title: ""
        Layout.fillWidth: true
        // La mitad del ancho cada uno, diga lo que diga su texto.
        Layout.preferredWidth: 1
        spacing: 5
        Label {
            text: field.title
            font.pixelSize: Theme.fontSmall
            color: Theme.textMuted
        }
        HxField {
            id: input
            Layout.fillWidth: true
            font.pixelSize: Theme.fontSettings
            fill: Theme.card
            edge: Theme.hairline
        }
    }

    ScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 16
            Item { Layout.preferredHeight: 1 }

            StudioOption {
                objectName: "studioKind"
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                choices: [{ value: "image", text: qsTr("Image"), icon: "image" },
                          { value: "video", text: qsTr("Video"), icon: "film" }]
                value: form.kind
                onChosen: value => form.studio.pickedKind = value
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                spacing: 7
                Label {
                    text: qsTr("What you want to see")
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textMuted
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 122
                    radius: 12
                    color: Theme.card
                    border.width: 1
                    border.color: prompt.activeFocus ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.45) : Theme.hairline
                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 4
                        TextArea {
                            id: prompt
                            objectName: "studioPrompt"
                            wrapMode: TextEdit.Wrap
                            placeholderText: form.scene ? qsTr("Where it is and what it does: walking by a river, next to a forest")
                                            : form.hasPicture && form.video || form.caps.photoRequired === true
                                                ? qsTr("What happens next: what moves and how the camera moves")
                                            : form.video ? qsTr("The scene, what moves and how the camera moves")
                                                        : qsTr("The subject, the style and the light")
                            placeholderTextColor: Theme.textDim
                            font.pixelSize: Theme.fontSize
                            color: Theme.text
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.accentText
                            background: null
                            Keys.onReturnPressed: event => {
                                if ((event.modifiers & Qt.ControlModifier) && generate.enabled) form.submit()
                                else event.accepted = false
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                visible: slots.children.length > 0 && ((form.video && form.studio.photoModel !== "") || form.caps.references > 0)
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                spacing: 7
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Pictures to start from")
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textMuted
                    }
                    Label {
                        objectName: "studioPictureNeed"
                        text: form.caps.photoRequired === true ? qsTr("Required") : qsTr("Optional")
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textDim
                    }
                }
                Row {
                    id: slots
                    Layout.fillWidth: true
                    spacing: 8
                    readonly property real slotWidth: Math.floor((width - 16) / 3)
                    StudioSlot {
                        objectName: "studioFirstFrame"
                        visible: form.video && form.studio.photoModel !== ""
                        width: slots.slotWidth
                        title: form.scene ? qsTr("Photo") : qsTr("First frame")
                        path: form.studio.service.pathOf(form.firstFrame)
                        onPicked: source => form.pick("firstFrame", source)
                        onCleared: form.firstFrame = ""
                    }
                    StudioSlot {
                        objectName: "studioLastFrame"
                        visible: form.video && form.caps.lastFrame === true
                        width: slots.slotWidth
                        title: qsTr("Last frame")
                        path: form.studio.service.pathOf(form.lastFrame)
                        onPicked: source => form.pick("lastFrame", source)
                        onCleared: form.lastFrame = ""
                    }
                    StudioSlot {
                        objectName: "studioReferencePicture"
                        visible: form.caps.references > 0
                        width: slots.slotWidth
                        title: form.video ? qsTr("Reference") : qsTr("Picture")
                        path: form.studio.service.pathOf(form.reference)
                        onPicked: source => form.pick("reference", source)
                        onCleared: form.reference = ""
                    }
                }
                StudioStart {
                    objectName: "studioStart"
                    visible: form.video && form.firstFrame !== ""
                    Layout.fillWidth: true
                    scene: form.toScene
                    missing: form.studio.sceneModel === "" && !form.studio.service.learning
                    canDownload: !form.studio.settings.remoteEngine
                    onChosen: scene => form.toScene = scene
                    onModelsRequested: form.studio.catalogRequested("image")
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                spacing: 10
                StudioOption {
                    objectName: "studioSeconds"
                    visible: form.video
                    Layout.fillWidth: true
                    title: qsTr("Duration")
                    choices: form.durations.map(s => ({ value: s, text: qsTr("%1 s").arg(Helpers.number(s)) }))
                    value: form.shownSeconds
                    onChosen: value => form.seconds = value
                }
                StudioOption {
                    objectName: "studioAspect"
                    Layout.fillWidth: true
                    title: qsTr("Shape")
                    // Con una imagen de partida, además, la suya.
                    choices: (form.hasPicture ? [{ value: "", text: qsTr("Its own"), hint: qsTr("The shape of the starting picture") }] : [])
                        .concat([{ value: "16:9", text: "16:9", ratio: 16 / 9 }, { value: "1:1", text: "1:1", ratio: 1 },
                                 { value: "9:16", text: "9:16", ratio: 9 / 16 }])
                    value: form.shownAspect
                    onChosen: value => form.aspect = value
                }
                // Un video, en las que diga el modelo; una imagen, por píxeles.
                StudioOption {
                    objectName: "studioQuality"
                    visible: choices.length > 0
                    Layout.fillWidth: true
                    title: qsTr("Quality")
                    choices: form.video ? (form.caps.resolutions || []).map(name => ({ value: name, text: name }))
                        : [{ value: "low", text: qsTr("Low") }, { value: "standard", text: qsTr("Normal") },
                           { value: "high", text: qsTr("High") }, { value: "max", text: qsTr("Max.") }]
                    value: form.shownResolution
                    onChosen: value => form.resolution = value
                }
                StudioOption {
                    objectName: "studioCount"
                    Layout.fillWidth: true
                    title: qsTr("Variants")
                    choices: [1, 2, 4].map(n => ({ value: n, text: String(n) }))
                    value: form.variants
                    onChosen: value => form.variants = value
                }
                Label {
                    objectName: "studioUnknown"
                    visible: form.studio.model !== "" && form.caps.known === false
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: form.studio.service.learning ? qsTr("Seeing what this model can do…")
                        : form.studio.service.learnError !== ""
                          ? qsTr("The engine could not open this model. It may need a newer engine: Settings › Updates. (%1)").arg(form.studio.service.learnError)
                          : qsTr("Hex learns what this model can do (qualities, durations, settings) the first time it generates with it.")
                    font.pixelSize: Theme.fontSmall
                    color: form.studio.service.learnError !== "" ? Theme.danger : Theme.textDim
                }
            }
            StudioLoras {
                objectName: "studioLoras"
                visible: form.video && form.caps.loras > 0
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                service: form.studio.service
                chosen: form.loras
                most: form.caps.loras || 0
                onChanged: chosen => form.loras = chosen
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                Layout.preferredHeight: 1
                color: Theme.panelEdge
            }
            AbstractButton {
                id: advanced
                objectName: "studioAdvanced"
                property bool open: false
                Layout.leftMargin: 18
                text: qsTr("Advanced")
                Accessible.name: text
                onClicked: open = !open
                contentItem: Row {
                    spacing: 7
                    HxIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "chevron-right"
                        size: 14
                        tone: advanced.hovered ? Theme.text : Theme.textMuted
                        rotation: advanced.open ? 90 : 0
                        Behavior on rotation { NumberAnimation { duration: 120 } }
                    }
                    Label {
                        text: advanced.text
                        font.pixelSize: Theme.fontSettings
                        color: advanced.hovered ? Theme.text : Theme.textMuted
                    }
                }
            }
            ColumnLayout {
                visible: advanced.open
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                spacing: 12
                RowLayout {
                    visible: form.caps.stepsFixed !== true || (form.video && form.caps.maxGuidance > 0)
                    Layout.fillWidth: true
                    spacing: 10
                    NumberField {
                        id: steps
                        inputName: "studioSteps"
                        visible: form.caps.stepsFixed !== true
                        title: qsTr("Steps")
                        placeholder: form.caps.steps > 0 ? String(form.caps.steps) : qsTr("The model's")
                        validator: IntValidator { bottom: 1; top: 1000 }
                    }
                    NumberField {
                        id: guidance
                        inputName: "studioGuidance"
                        visible: form.video && form.caps.maxGuidance > 0
                        title: qsTr("Guidance")
                        placeholder: form.caps.guidance >= 0 ? Helpers.number(form.caps.guidance) : ""
                        validator: RegularExpressionValidator { regularExpression: /\d{1,3}([.,]\d{0,2})?/ }
                    }
                }
                NumberField {
                    id: seed
                    inputName: "studioSeed"
                    title: qsTr("Seed")
                    placeholder: qsTr("Random")
                    validator: RegularExpressionValidator { regularExpression: /\d{0,15}/ }
                }
                NumberField {
                    id: negative
                    inputName: "studioNegative"
                    visible: form.video && form.caps.negative === true
                    title: qsTr("What you do not want to see")
                    placeholder: qsTr("text, watermarks, blur…")
                }
                RowLayout {
                    visible: !form.video && form.caps.transparent === true
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Transparent background")
                        font.pixelSize: Theme.fontSettings
                        color: Theme.textSoft
                    }
                    HxSwitch {
                        objectName: "studioTransparent"
                        text: qsTr("Transparent background")
                        on: form.transparent
                        onClicked: form.transparent = !form.transparent
                    }
                }
            }
            Item { Layout.preferredHeight: 4 }
        }
    }

    // ---- Generar ----
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: Theme.panelEdge
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 18
        Layout.rightMargin: 18
        Layout.topMargin: 12
        Layout.bottomMargin: 14
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            // Lo que impide generar, dicho; si nada, lo que saldrá.
            Label {
                id: problem
                objectName: "studioProblem"
                visible: text !== ""
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSmall
                color: Theme.danger
            }
            Label {
                objectName: "studioOutcome"
                visible: problem.text === ""
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSmall
                color: form.studio.chatBusy ? Theme.textSoft : Theme.textDim
                text: {
                    if (form.studio.model === "")
                        return form.video ? qsTr("There is no video model. Download one in Settings › Models, or choose its file above.")
                                          : qsTr("There is no image model. Download one in Settings › Models, or choose its file above.")
                    if (form.studio.chatBusy)
                        return qsTr("The chat is answering: you can generate when it finishes.")
                    if (form.photoMissing)
                        return qsTr("This model starts from a photo: add one.")
                    if (form.scene)
                        return form.studio.sceneModel !== "" ? qsTr("First you see the scene. If you like it, you animate it.")
                             : form.studio.service.learning ? qsTr("Seeing what this model can do…") : ""
                    const out = form.caps.known ? form.studio.service.outcome(form.kind, form.studio.model, form.values()) : {}
                    if (!out.width)
                        return ""
                    const size = out.width + " × " + out.height
                    return form.video ? qsTr("%1 frames · %2").arg(out.frames).arg(size) : size
                }
            }
        }
        HxButton {
            id: generate
            objectName: "studioGenerate"
            kind: "accent"
            cornerRadius: height / 2
            padding: 10
            leftPadding: 20
            rightPadding: 20
            font.weight: Font.Bold
            text: form.studio.service.working || form.studio.service.waitingForCard ? qsTr("Add to the queue")
                : form.scene ? qsTr("Create the scene") : qsTr("Generate")
            enabled: prompt.text.trim() !== "" && form.studio.model !== "" && !form.photoMissing && !form.studio.chatBusy
                     && (!form.scene || form.studio.sceneModel !== "")
            onClicked: form.submit()
        }
    }
}
