import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Una petición del Estudio en la barra lateral: su miniatura, lo que se pidió y
// qué salió o, si se está haciendo, por dónde va.
ItemDelegate {
    id: row
    required property StudioState studio
    // De `Studio.requests`.
    required property var request
    readonly property var results: request.results
    readonly property bool running: results.some(r => r.state === "running")
    readonly property int waiting: results.filter(r => r.state === "pending").length
    readonly property var best: results.find(r => r.state === "done") || null
    readonly property bool active: running || waiting > 0
    objectName: "studioRow"
    implicitHeight: content.implicitHeight + 14
    padding: 7
    leftPadding: 10
    rightPadding: 6
    highlighted: request.id === studio.requestId
    Accessible.name: title.text
    onClicked: studio.show(request.id, 0)

    readonly property string about: {
        if (running)
            return studio.progressText
        if (waiting > 0)
            return studio.stateText(results.find(r => r.state === "pending"))
        const parts = [request.kind === "video" ? qsTr("Video") : request.form.scene === true ? qsTr("Scene") : qsTr("Image")]
        if (best === null)
            parts.push(studio.stateText(results[0]))
        else if (request.kind === "video")
            parts.push(studio.duration(best))
        if (results.length > 1)
            parts.push(qsTr("%1 variants").arg(results.length))
        return parts.join(" · ")
    }

    background: Rectangle {
        radius: Theme.radius
        color: row.highlighted || row.hovered ? Theme.surface : "transparent"
    }
    contentItem: RowLayout {
        id: content
        spacing: 10
        StudioThumb {
            Layout.preferredWidth: 46
            Layout.preferredHeight: 30
            radius: 5
            color: row.highlighted || row.hovered ? Theme.control : Theme.card
            video: row.request.kind === "video"
            path: row.best ? row.best.path : ""
            HxIcon {
                visible: row.best === null
                anchors.centerIn: parent
                name: row.request.kind === "video" ? "film" : "image"
                size: 14
                tone: Theme.textDim
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                id: title
                Layout.fillWidth: true
                text: row.request.form.prompt.replace(/\s+/g, " ")
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: Theme.fontList
                color: Theme.text
            }
            Rectangle {
                visible: row.running
                Layout.fillWidth: true
                Layout.preferredHeight: 3
                Layout.topMargin: 2
                radius: 1.5
                color: Theme.control
                Rectangle {
                    width: parent.width * Math.max(0, row.studio.progress)
                    height: 3
                    radius: 1.5
                    color: Theme.accent
                }
            }
            Label {
                objectName: "studioRowAbout"
                Layout.fillWidth: true
                text: row.about
                elide: Text.ElideRight
                font.pixelSize: Theme.fontSmall
                font.features: { "tnum": 1 }
                color: Theme.textDim
            }
        }
        HxButton {
            objectName: "studioRowDelete"
            kind: "quiet"
            text: "✕"
            font.pixelSize: Theme.fontSmall
            padding: 4
            leftPadding: 6
            rightPadding: 6
            hint: qsTr("Delete")
            // Lo que se está haciendo, antes se para.
            enabled: !row.running
            opacity: enabled && (row.hovered || row.highlighted) ? 1 : 0
            onClicked: row.studio.deleteRequested(row.request.id, 0)
        }
    }
}
