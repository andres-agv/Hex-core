import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// El plan de una tarea de muchos pasos (`update_plan`), encima de la respuesta:
// los pasos en orden, cada uno con cómo va, y bajo los hechos lo que se
// comprobó. Solo se ve el último plan del mensaje. Sin fondo propio, como la
// tarjeta del tiempo: un borde fino sobre la conversación.
Rectangle {
    id: card
    objectName: "planCard"
    property var plan: ({})
    readonly property var steps: plan.steps || []
    readonly property int done: steps.filter(s => s.status === "done").length

    implicitWidth: 460
    implicitHeight: column.implicitHeight + 24
    radius: 12
    color: "transparent"
    border.color: Theme.surfaceHover

    ColumnLayout {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
        spacing: 7

        Label {
            objectName: "planTitle"
            text: qsTr("Plan · %1 of %2 done").arg(card.done).arg(card.steps.length)
            font.pixelSize: Theme.fontSmall + 1
            color: Theme.textSoft
        }

        Repeater {
            model: card.steps
            RowLayout {
                id: row
                required property var modelData
                readonly property string status: modelData.status
                Layout.fillWidth: true
                spacing: 9

                // Hecho, una marca; en marcha, un punto del acento; parado por
                // la persona, una cruz; pendiente, un círculo vacío.
                Item {
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 2
                    implicitWidth: 16
                    implicitHeight: 16
                    HxIcon {
                        anchors.centerIn: parent
                        visible: row.status === "done" || row.status === "blocked"
                        name: row.status === "done" ? "check" : "circle-x"
                        size: 15
                        tone: row.status === "done" ? Theme.accent : Theme.danger
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: row.status === "pending" || row.status === "in_progress"
                        width: 12
                        height: 12
                        radius: 6
                        color: row.status === "in_progress" ? Theme.accent : "transparent"
                        border.width: row.status === "in_progress" ? 0 : 1.5
                        border.color: Theme.textMuted
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        objectName: "planStep"
                        Layout.fillWidth: true
                        text: row.modelData.text
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        font.pixelSize: Theme.fontSmall + 1
                        font.weight: row.status === "in_progress" ? Font.DemiBold : Font.Normal
                        color: row.status === "done" ? Theme.textSoft : Theme.text
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: text !== "" && (row.status === "done" || row.status === "blocked")
                        text: row.modelData.result || ""
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        font.pixelSize: Theme.fontSmall
                        color: row.status === "blocked" ? Theme.danger : Theme.textMuted
                    }
                }
            }
        }
    }
}
