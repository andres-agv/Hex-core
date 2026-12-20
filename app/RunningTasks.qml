import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Lo que los comandos del modelo dejaron en marcha: un servidor, una
// compilación que pasó de los 30 segundos. Pulsando una, su salida en el
// panel; con la x se para (si el modelo se lía, la persona lo corta).
ColumnLayout {
    id: running
    objectName: "runningTasks"
    // Quiere ver la salida de una: la ruta de su registro.
    signal logRequested(string path)
    visible: BackgroundTasks.tasks.length > 0
    spacing: 2
    // Para que «hace N min» avance sin volver a pedir la lista.
    property date now: new Date()
    Timer {
        interval: 30000
        running: running.visible
        repeat: true
        onTriggered: running.now = new Date()
    }
    Label {
        Layout.fillWidth: true
        Layout.topMargin: 8
        text: qsTr("Running").toLocaleUpperCase()
        font.pixelSize: Theme.fontSmall - 1
        font.weight: Font.DemiBold
        font.letterSpacing: 1.4
        color: Theme.textDim
        leftPadding: 10
    }
    Repeater {
        model: BackgroundTasks.tasks
        AbstractButton {
            id: task
            required property var modelData
            readonly property int minutes: Math.max(0, Math.floor((running.now - modelData.started) / 60000))
            objectName: "runningTask"
            Layout.fillWidth: true
            implicitHeight: taskRow.implicitHeight + 12
            text: modelData.command
            Accessible.name: qsTr("%1, running. Show its output").arg(text)
            ToolTip.text: text
            ToolTip.visible: hovered
            ToolTip.delay: 600
            onClicked: running.logRequested(modelData.log)
            background: Rectangle {
                radius: 8
                color: task.hovered ? Theme.surfaceHover : "transparent"
            }
            contentItem: Item {
                RowLayout {
                    id: taskRow
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 4
                    spacing: 10
                    HxIcon {
                        name: "terminal"
                        size: 16
                        tone: Theme.accent
                    }
                    Label {
                        Layout.fillWidth: true
                        text: task.text
                        font.pixelSize: Theme.fontSmall
                        color: Theme.text
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }
                    Label {
                        text: task.minutes < 1 ? qsTr("now") : qsTr("%1 min").arg(task.minutes)
                        font.pixelSize: Theme.fontSmall
                        font.features: { "tnum": 1 }
                        color: Theme.textMuted
                    }
                    AbstractButton {
                        id: stopTask
                        objectName: "stopRunningTask"
                        text: qsTr("Stop it")
                        implicitWidth: 24
                        implicitHeight: 24
                        Accessible.name: text
                        ToolTip.text: text
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        onClicked: BackgroundTasks.stop(task.modelData.pid)
                        background: Rectangle {
                            radius: 6
                            color: stopTask.hovered ? Theme.surfaceHover : "transparent"
                        }
                        contentItem: Item {
                            HxIcon {
                                anchors.centerIn: parent
                                name: "x"
                                size: 13
                                tone: stopTask.hovered ? Theme.text : Theme.textSoft
                            }
                        }
                    }
                }
            }
        }
    }
}
