import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// El Estudio en la barra lateral: una petición nueva, lo que se está generando
// y lo que espera, y debajo todo lo hecho, por fechas y con su buscador.
ColumnLayout {
    id: list
    required property StudioState studio
    readonly property var active: studio.service.requests
        .filter(r => r.results.some(one => one.state === "running" || one.state === "pending")).reverse()
    readonly property var made: {
        const words = search.text.toLowerCase().split(/\s+/).filter(word => word !== "")
        return studio.service.requests.filter(r =>
            !r.results.some(one => one.state === "running" || one.state === "pending")
            && words.every(word => r.form.prompt.toLowerCase().indexOf(word) >= 0))
    }
    spacing: 4

    HxButton {
        id: newRow
        objectName: "studioNew"
        kind: "quiet"
        align: Text.AlignLeft
        text: qsTr("New request")
        quietText: Theme.text
        leftPadding: 11 + 16 + 9
        Layout.fillWidth: true
        Layout.topMargin: 4
        onClicked: list.studio.startNew()
        HxIcon {
            x: 11
            anchors.verticalCenter: parent.verticalCenter
            name: "plus"
            tone: Theme.text
        }
    }

    // ---- Lo que está en marcha ----
    RowLayout {
        visible: list.active.length > 0
        Layout.fillWidth: true
        Layout.topMargin: 10
        spacing: 6
        Label {
            objectName: "studioQueueTitle"
            Layout.fillWidth: true
            leftPadding: 10
            text: (list.studio.service.paused ? qsTr("Paused") : list.studio.service.waitingForCard ? qsTr("Waiting")
                                              : qsTr("Generating")).toLocaleUpperCase()
            font.pixelSize: Theme.fontSmall - 1
            font.weight: Font.DemiBold
            font.letterSpacing: 1.4
            color: Theme.textDim
        }
        Label {
            visible: list.studio.service.pending > 0 && !queueResume.visible
            rightPadding: 8
            text: qsTr("%1 in the queue").arg(list.studio.service.pending)
            font.pixelSize: Theme.fontSmall
            color: Theme.textDim
        }
        HxButton {
            id: queueResume
            objectName: "studioQueueResume"
            visible: list.studio.service.paused && list.studio.service.pending > 0
            kind: "quiet"
            quietText: Theme.accent
            padding: 3
            font.pixelSize: Theme.fontSmall
            text: qsTr("Continue")
            enabled: !list.studio.chatBusy
            onClicked: list.studio.service.resume()
        }
    }
    ListView {
        objectName: "studioQueue"
        visible: list.active.length > 0
        Layout.fillWidth: true
        // Con mucha cola, que quede sitio para lo hecho.
        Layout.preferredHeight: Math.min(contentHeight, list.height * 0.4)
        clip: true
        spacing: 2
        model: list.active
        delegate: StudioRow {
            required property var modelData
            width: ListView.view.width
            studio: list.studio
            request: modelData
        }
    }

    // ---- Lo hecho ----
    HxField {
        id: search
        objectName: "studioSearch"
        visible: list.made.length > 0 || text !== ""
        placeholderText: qsTr("Search what you have made")
        font.pixelSize: Theme.fontSmall
        padding: 5
        Layout.fillWidth: true
        Layout.topMargin: 10
        Layout.bottomMargin: 2
        Keys.onEscapePressed: text = ""
    }
    Label {
        objectName: "studioNothing"
        visible: list.made.length === 0 && (search.text !== "" || list.active.length === 0)
        text: list.studio.service.storageError !== "" ? qsTr("What you make will not be kept: %1").arg(list.studio.service.storageError)
            : search.text !== "" ? qsTr("Nothing found.") : qsTr("Nothing made yet.")
        font.pixelSize: Theme.fontSmall
        color: Theme.textDim
        leftPadding: 6
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    ListView {
        id: gallery
        objectName: "studioGallery"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 2
        ScrollBar.vertical: ScrollBar {}
        // La lista llega entera cada vez que cambia algo: que no salte arriba.
        readonly property var rows: list.made
        onRowsChanged: {
            const at = contentY
            model = rows
            contentY = Math.max(originY, Math.min(at, originY + contentHeight - height))
        }
        delegate: ColumnLayout {
            id: entry
            required property var modelData
            required property int index
            width: ListView.view.width
            spacing: 0
            Label {
                visible: entry.index === 0 || (gallery.rows[entry.index - 1] || entry.modelData).period !== entry.modelData.period
                text: Helpers.periodName(entry.modelData.period).toLocaleUpperCase()
                font.pixelSize: Theme.fontSmall - 1
                font.weight: Font.DemiBold
                font.letterSpacing: 1.4
                color: Theme.textDim
                leftPadding: 10
                topPadding: 14
                bottomPadding: 6
            }
            StudioRow {
                Layout.fillWidth: true
                studio: list.studio
                request: entry.modelData
            }
        }
    }
}
