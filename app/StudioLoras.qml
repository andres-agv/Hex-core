import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// Las LoRA de un video en el formulario: ficheros de estilo, movimiento o
// personaje, cada uno con su fuerza. Las que van por parejas (Wan 2.2) son una
// sola fila: `Studio.lorasOf` busca la otra mitad por el nombre.
ColumnLayout {
    id: loras
    required property Studio service
    // Las puestas: `{ high, low, strength }`, como las guarda la petición.
    property var chosen: []
    property int most: 8
    signal changed(var chosen)
    spacing: 7

    function add(files) {
        const known = chosen.map(l => l.high + "|" + (l.low || ""))
        const fresh = service.lorasOf(files.map(f => f.toString())).filter(l => !known.includes(l.high + "|" + (l.low || "")))
        if (fresh.length > 0)
            changed(chosen.concat(fresh).slice(0, most))
    }
    function put(index, strength) {
        changed(chosen.map((l, i) => i === index ? Object.assign({}, l, { strength: strength }) : l))
    }
    // El nombre del fichero, sin la extensión ni qué mitad es.
    function nameOf(lora) {
        const file = String(lora.high !== "-" ? lora.high : lora.low).split(/[\\/]/).pop().replace(/\.safetensors$/i, "")
        const clean = lora.low ? file.replace(/[ _-]*(high|low)([ _-]?noise)?/i, "") : file
        return clean !== "" ? clean : file
    }

    FileDialog {
        id: dialog
        title: qsTr("Choose LoRA files")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("LoRA files") + " (*.safetensors)"]
        onAccepted: loras.add(selectedFiles)
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: qsTr("Styles and characters (LoRA)")
            elide: Text.ElideRight
            font.pixelSize: Theme.fontSmall
            color: Theme.textMuted
        }
        Label {
            text: qsTr("Optional")
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
        }
    }
    Repeater {
        model: loras.chosen
        Rectangle {
            id: row
            required property var modelData
            required property int index
            objectName: "studioLora"
            Layout.fillWidth: true
            implicitHeight: 38
            radius: 10
            color: Theme.card
            border.width: 1
            border.color: Theme.hairline
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 11
                anchors.rightMargin: 5
                spacing: 6
                Label {
                    objectName: "studioLoraName"
                    Layout.fillWidth: true
                    text: loras.nameOf(row.modelData)
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    font.pixelSize: Theme.fontSettings
                    color: Theme.text
                    HoverHandler { id: hover }
                    ToolTip.visible: hover.hovered
                    ToolTip.delay: 600
                    ToolTip.text: [row.modelData.high, row.modelData.low].filter(f => f && f !== "-")
                        .map(f => f.split(/[\\/]/).pop()).join("\n")
                }
                HxField {
                    objectName: "studioLoraStrength"
                    Layout.preferredWidth: 52
                    implicitHeight: 28
                    padding: 4
                    leftPadding: 6
                    rightPadding: 6
                    horizontalAlignment: TextInput.AlignHCenter
                    fill: Theme.surface
                    font.pixelSize: Theme.fontSettings
                    Accessible.name: qsTr("Strength")
                    ToolTip.text: qsTr("Strength: 1 is what it was made for; less, softer")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    validator: RegularExpressionValidator { regularExpression: /-?\d{0,2}([.,]\d{0,2})?/ }
                    Component.onCompleted: text = String(row.modelData.strength).replace(".", Qt.locale().decimalPoint)
                    onEditingFinished: {
                        const value = Number(text.replace(",", "."))
                        if (text.trim() === "" || isNaN(value))
                            text = String(row.modelData.strength).replace(".", Qt.locale().decimalPoint)
                        else if (value !== row.modelData.strength)
                            loras.put(row.index, Math.max(-10, Math.min(10, value)))
                    }
                }
                HxButton {
                    objectName: "studioLoraRemove"
                    kind: "quiet"
                    text: "✕"
                    font.pixelSize: Theme.fontSmall
                    padding: 4
                    leftPadding: 6
                    rightPadding: 6
                    hint: qsTr("Remove")
                    onClicked: loras.changed(loras.chosen.filter((l, i) => i !== row.index))
                }
            }
        }
    }
    SettingsButton {
        objectName: "studioLoraAdd"
        visible: loras.chosen.length < loras.most
        text: qsTr("Add LoRA…")
        onClicked: dialog.open()
    }
}
