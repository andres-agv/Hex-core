import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Configuración › Conversación: el agente con el modelo cargado. Lo que viene en
// el bloque `agent` del catálogo para ese modelo y, encima, lo que la persona
// cambie aquí (Settings::agentOverride, por el nombre del fichero). Un campo
// vacío sigue al modelo; «Volver a lo del modelo» lo quita todo.
SettingsGroup {
    id: group
    objectName: "agentProfileGroup"
    required property AppSettings settings
    required property ChatSession chat
    // Lo cambiado aquí para el modelo cargado, con las claves del catálogo.
    property var overrides: ({})
    readonly property var model: chat.agentModelProfile
    readonly property string modelFile: chat.modelPath.replace(/\\/g, "/").split("/").pop()

    function reload() { overrides = chat.modelPath === "" ? ({}) : settings.agentOverrideMap(chat.modelPath) }
    Component.onCompleted: reload()
    Connections {
        target: group.settings
        function onAgentOverridesChanged() { group.reload() }
    }
    Connections {
        target: group.chat
        function onModelChanged() { group.reload() }
    }

    // Cambia una clave; `undefined` la quita y vuelve a seguir al modelo.
    function put(key, value) { settings.setAgentOverride(chat.modelPath, key, value) }
    // Lo escrito en un campo: vacío sigue al modelo; si no vale, no se guarda.
    function typed(key, text, low, high) {
        const clean = text.trim().replace(",", ".")
        if (clean === "") {
            put(key, undefined)
            return
        }
        const value = Number(clean)
        if (isFinite(value) && value >= low && value <= high)
            put(key, value)
    }
    function shown(key) {
        const value = overrides[key]
        return value === undefined || value === null ? "" : String(value)
    }
    // Lo que dice el modelo, para el texto de ayuda del campo.
    function modelSays(key, none) { return model[key] === undefined ? none : String(model[key]) }

    readonly property var levels: [qsTr("None"), qsTr("Light"), qsTr("Moderate"), qsTr("High")]
    readonly property int modelThinking: model.min_thinking === undefined ? 0 : model.min_thinking

    visible: chat.modelPath !== ""
    title: qsTr("Agent with %1").arg(modelFile)

    SettingRow {
        visible: group.chat.canThink
        title: qsTr("Minimum reasoning")
        description: qsTr("In agent mode it reasons at least this much. The model's: %1.")
                         .arg(group.levels[group.modelThinking])
        SegmentBar {
            Segment {
                objectName: "agentThinkingModel"
                text: qsTr("The model's")
                checked: group.overrides.min_thinking === undefined
                onClicked: group.put("min_thinking", undefined)
            }
            Repeater {
                model: group.levels
                Segment {
                    required property int index
                    required property string modelData
                    objectName: "agentThinking" + index
                    text: modelData
                    checked: group.overrides.min_thinking !== undefined
                             && (group.overrides.min_thinking === null ? 0 : group.overrides.min_thinking) === index
                    onClicked: group.put("min_thinking", index === 0 ? null : index)
                }
            }
        }
    }
    SettingRow {
        title: qsTr("Temperature")
        description: qsTr("Empty: the model's (%1). In chat the one above still applies.")
                         .arg(group.modelSays("temperature", qsTr("the app's")))
        SettingsField {
            objectName: "agentTemperature"
            text: group.shown("temperature")
            placeholderText: group.modelSays("temperature", qsTr("0 to 2"))
            Layout.preferredWidth: 72
            horizontalAlignment: TextInput.AlignHCenter
            onEditingFinished: group.typed("temperature", text, 0, 2)
        }
    }
    SettingRow {
        title: qsTr("Top-k and top-p")
        description: qsTr("How many candidate words it picks from (1 to 64) and how much of their weight (0 to 1). "
                          + "Empty: the model's, or the engine's. Needs the engine from 2026.12.12.")
        SettingsField {
            objectName: "agentTopK"
            text: group.shown("top_k")
            placeholderText: group.modelSays("top_k", "k")
            Layout.preferredWidth: 60
            horizontalAlignment: TextInput.AlignHCenter
            onEditingFinished: group.typed("top_k", text, 1, 64)
        }
        SettingsField {
            objectName: "agentTopP"
            text: group.shown("top_p")
            placeholderText: group.modelSays("top_p", "p")
            Layout.preferredWidth: 60
            horizontalAlignment: TextInput.AlignHCenter
            onEditingFinished: group.typed("top_p", text, 0.01, 1)
        }
    }
    SettingRow {
        visible: group.model.tools !== undefined
        title: qsTr("Only the tools this model handles")
        description: qsTr("Its catalog entry leaves some out: they stay chosen, but are not offered to it.")
        HxSwitch {
            objectName: "agentLimitTools"
            text: qsTr("Only the tools this model handles")
            on: group.overrides.tools !== null
            onClicked: group.put("tools", group.overrides.tools === null ? undefined : null)
        }
    }

    actions: SettingsButton {
        objectName: "agentProfileReset"
        visible: Object.keys(group.overrides).length > 0
        text: qsTr("Back to the model's")
        onClicked: group.settings.forgetAgentOverride(group.chat.modelPath)
    }
}
