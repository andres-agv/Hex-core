import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Los observadores del agente y los comandos que siguen en marcha: arriba los
// que corren y, plegados, los que ya no. Pulsando uno, su salida en el panel;
// con sus botones se para, se reactiva o se borra. Lo lleva `Watchers`, así que
// aquí se ve lo que hay aunque el modelo se haya olvidado.
ColumnLayout {
    id: running
    objectName: "runningTasks"
    required property Watchers watchers
    // Quiere ver la salida de uno: la ruta de su registro.
    signal logRequested(string path)
    property bool showInactive: false
    // Los que caben sin empujar fuera las conversaciones.
    readonly property int maxRows: 5
    readonly property int rowHeight: 44
    visible: watchers.active.length > 0 || watchers.inactive.length > 0
    spacing: 2
    // Para que «acaba en N min» avance sin volver a pedir la lista.
    property date now: new Date()
    Timer {
        interval: 20000
        running: running.visible
        repeat: true
        onTriggered: running.now = new Date()
    }

    function span(ms) {
        const minutes = Math.max(0, Math.round(ms / 60000))
        if (minutes < 60)
            return qsTr("%1 min").arg(minutes)
        const hours = Math.floor(minutes / 60)
        if (hours >= 48)
            return qsTr("%1 days").arg(Math.floor(hours / 24))
        return minutes % 60 === 0 ? qsTr("%1 h").arg(hours) : qsTr("%1 h %2 min").arg(hours).arg(minutes % 60)
    }
    // Cómo está, en pocas palabras. Con `now` para que avance.
    function stateOf(watcher, now) {
        if (watcher.stopping)
            return qsTr("Stopping…")
        if (watcher.state === "active") {
            if (watcher.mode === "always")
                return qsTr("Always on")
            if (watcher.mode === "for")
                return qsTr("Ends in %1").arg(span(watcher.expires - now))
            return now - watcher.started < 60000 ? qsTr("Started now") : qsTr("Running for %1").arg(span(now - watcher.started))
        }
        if (watcher.state === "done")
            return qsTr("Finished")
        if (watcher.state === "expired")
            return qsTr("Its time ran out")
        if (watcher.state === "failed")
            return qsTr("Failed")
        return watcher.reason === "closed" ? qsTr("Stopped when Hex closed") : qsTr("Stopped")
    }

    component RowButton: AbstractButton {
        id: rowButton
        property string glyph
        implicitWidth: 24
        implicitHeight: 24
        Accessible.name: text
        ToolTip.text: text
        ToolTip.visible: hovered
        ToolTip.delay: 400
        background: Rectangle {
            radius: 6
            color: rowButton.hovered ? Theme.surfaceHover : "transparent"
        }
        contentItem: Item {
            HxIcon {
                anchors.centerIn: parent
                name: rowButton.glyph
                size: 13
                tone: rowButton.hovered ? Theme.text : Theme.textSoft
            }
        }
    }

    component WatcherRow: AbstractButton {
        id: task
        required property var modelData
        readonly property bool active: modelData.state === "active"
        objectName: active ? "runningTask" : "stoppedTask"
        width: ListView.view ? ListView.view.width : 0
        height: running.rowHeight
        text: modelData.name
        Accessible.name: qsTr("%1. %2. Show its output").arg(text).arg(status.text)
        ToolTip.text: [modelData.purpose !== "" ? modelData.purpose : modelData.command,
                       modelData.lastEvent ? qsTr("Last warning: %1").arg(modelData.lastEvent) : "",
                       modelData.wake ? qsTr("Then the agent will: %1").arg(modelData.wake) : ""].filter(t => t !== "").join("\n")
        ToolTip.visible: hovered
        ToolTip.delay: 600
        onClicked: running.logRequested(modelData.log)
        background: Rectangle {
            radius: 8
            color: task.hovered ? Theme.surfaceHover : "transparent"
        }
        contentItem: Item {
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 4
                spacing: 10
                HxIcon {
                    name: "eye"
                    size: 16
                    tone: task.active ? Theme.accent : Theme.textDim
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Label {
                        Layout.fillWidth: true
                        text: task.text
                        font.pixelSize: Theme.fontSmall
                        color: task.active ? Theme.text : Theme.textSoft
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }
                    Label {
                        id: status
                        objectName: "watcherState"
                        Layout.fillWidth: true
                        text: running.stateOf(task.modelData, running.now)
                        font.pixelSize: Theme.fontSmall - 1
                        font.features: { "tnum": 1 }
                        color: Theme.textMuted
                        elide: Text.ElideRight
                        maximumLineCount: 1
                    }
                }
                RowButton {
                    objectName: "stopRunningTask"
                    visible: task.active && !task.modelData.stopping
                    glyph: "x"
                    text: qsTr("Stop it")
                    onClicked: running.watchers.stopByPerson(task.modelData.id)
                }
                RowButton {
                    objectName: "resumeStoppedTask"
                    visible: !task.active
                    glyph: "play"
                    text: qsTr("Reactivate")
                    onClicked: running.watchers.resumeByPerson(task.modelData.id)
                }
                RowButton {
                    objectName: "deleteStoppedTask"
                    visible: !task.active
                    glyph: "trash"
                    text: qsTr("Delete")
                    onClicked: running.watchers.removeByPerson(task.modelData.id)
                }
            }
        }
    }

    Label {
        Layout.fillWidth: true
        Layout.topMargin: 8
        text: qsTr("Watchers").toLocaleUpperCase()
        font.pixelSize: Theme.fontSmall - 1
        font.weight: Font.DemiBold
        font.letterSpacing: 1.4
        color: Theme.textDim
        leftPadding: 10
    }
    ListView {
        objectName: "activeWatchers"
        Layout.fillWidth: true
        implicitHeight: Math.min(count, running.maxRows) * running.rowHeight
        visible: count > 0
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: running.watchers.active
        delegate: WatcherRow {}
    }
    AbstractButton {
        id: fold
        objectName: "inactiveWatchersToggle"
        visible: running.watchers.inactive.length > 0
        Layout.fillWidth: true
        implicitHeight: 28
        text: qsTr("Deactivated (%1)").arg(running.watchers.inactive.length)
        Accessible.name: text
        onClicked: running.showInactive = !running.showInactive
        background: Rectangle {
            radius: 8
            color: fold.hovered ? Theme.surfaceHover : "transparent"
        }
        contentItem: RowLayout {
            spacing: 10
            HxIcon {
                Layout.leftMargin: 10
                name: running.showInactive ? "chevron-down" : "chevron-right"
                size: 14
                tone: Theme.textDim
            }
            Label {
                Layout.fillWidth: true
                text: fold.text
                font.pixelSize: Theme.fontSmall
                color: Theme.textMuted
                elide: Text.ElideRight
            }
        }
    }
    ListView {
        objectName: "inactiveWatchers"
        Layout.fillWidth: true
        implicitHeight: Math.min(count, running.maxRows) * running.rowHeight
        visible: running.showInactive && count > 0
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: running.watchers.inactive
        delegate: WatcherRow {}
        ScrollBar.vertical: ScrollBar {}
    }
}
