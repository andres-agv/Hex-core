import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Lo que baja mientras se hace la bienvenida: el motor Héctor y el modelo
// elegido, cada uno con su barra. Se enseña en una esquina durante la intro y
// los pasos, y dentro del último paso a lo ancho (`wide`).
ColumnLayout {
    id: list
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engines
    // La variante elegida en la bienvenida (`modelo/variante`), si se eligió una del catálogo.
    property string modelKey: ""
    property bool wide: false
    spacing: 6

    readonly property bool engineBusy: engines.state === "downloading" || engines.state === "verifying"
    readonly property bool engineReady: settings.runtimePath !== "" && !engineBusy
    readonly property var variant: find(modelKey)
    readonly property bool modelReady: variant ? variant.state === "installed"
                                               : settings.modelPath !== ""
    readonly property bool allReady: engineReady && modelReady

    function find(key) {
        if (key === "")
            return null
        for (const m of models.catalog)
            for (const v of m.variants)
                if (v.key === key)
                    return { name: m.name, state: v.state, received: Helpers.received(models.progress, v), size: v.size, error: v.error }
        return null
    }
    function percent(done, total) {
        return Math.floor(100 * done / Math.max(1, total)) + " %"
    }

    readonly property var rows: {
        const out = []
        // El motor.
        let note = "", fraction = 0
        if (engineReady) {
            note = "✓"
            fraction = 1
        } else if (engineBusy) {
            note = engines.state === "verifying" ? qsTr("Checking") : percent(engines.received, engines.total)
            fraction = engines.received / Math.max(1, engines.total)
        } else if (engines.state === "paused") {
            note = qsTr("Paused")
            fraction = engines.received / Math.max(1, engines.total)
        } else if (engines.state === "failed" || engines.manifestState === "error") {
            note = qsTr("No connection")
        } else {
            note = "…"
        }
        out.push({ id: "engine", name: qsTr("Héctor engine"), note: note, fraction: fraction })
        // El modelo.
        if (variant) {
            let n = "", f = variant.received / Math.max(1, variant.size)
            if (variant.state === "installed") {
                n = "✓"
                f = 1
            } else if (variant.state === "verifying") {
                n = qsTr("Checking")
            } else if (variant.state === "paused") {
                n = qsTr("Paused")
            } else if (variant.state === "failed") {
                n = qsTr("Failed")
            } else {
                n = percent(variant.received, variant.size)
            }
            out.push({ id: "model", name: variant.name, note: n, fraction: f })
        } else if (settings.modelPath !== "") {
            out.push({ id: "model", name: Helpers.fileName(settings.modelPath).replace(/\.hnf$/i, ""), note: "✓", fraction: 1 })
        }
        return out
    }

    Repeater {
        model: list.rows
        Rectangle {
            required property var modelData
            objectName: "welcomeDownload_" + modelData.id
            Layout.preferredWidth: list.wide ? -1 : 250
            Layout.fillWidth: list.wide
            implicitHeight: inner.implicitHeight + 16
            radius: 10
            color: Qt.rgba(Theme.card.r, Theme.card.g, Theme.card.b, 0.92)
            border.width: 1
            border.color: Theme.hairline
            ColumnLayout {
                id: inner
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: modelData.name
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Label {
                        objectName: "welcomeDownloadNote"
                        text: modelData.note
                        font.pixelSize: 12
                        color: Theme.textSoft
                    }
                }
                DownloadProgress {
                    fraction: modelData.fraction
                }
            }
        }
    }
}
