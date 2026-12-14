import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HexCore.Backend

// El paso «Elige tu primer modelo» de la bienvenida: la tarjeta gráfica y los
// modelos de texto del catálogo, cada uno en la variante que le toca a esa
// tarjeta. Elegir uno lo empieza a bajar en el momento (la bienvenida sigue
// mientras tanto); uno ya bajado se usa sin más. También se puede dar un .hnf
// que ya se tenga.
ColumnLayout {
    id: step
    required property AppSettings settings
    required property ModelLibrary models
    // La variante elegida (`modelo/variante`); vacía si no se ha elegido ninguna.
    property string chosenKey: ""
    signal chosen(string key)
    spacing: 14

    // De cada modelo de texto, la variante que se ofrece: la que ya esté bajada o
    // bajándose y, si no, la que el catálogo prefiere para esta tarjeta.
    readonly property var offers: {
        const out = []
        for (const m of models.catalog) {
            if (m.kind === "image" || m.variants.length === 0)
                continue
            const v = m.variants.find(x => x.state !== "available")
                   || m.variants.find(x => x.key === m.preferred) || m.variants[0]
            out.push({ model: m, variant: v })
        }
        // Los que caben (o ya están bajados), primero; dentro, el orden del catálogo.
        const usable = o => o.model.fits || o.variant.state === "installed"
        return out.filter(usable).concat(out.filter(o => !usable(o)))
    }
    // Se recomienda el primero del catálogo que cabe: el catálogo va en orden.
    readonly property string recommendedKey: {
        const fit = offers.find(o => o.model.fits)
        return fit ? fit.variant.key : ""
    }

    function choose(offer) {
        const v = offer.variant
        if (v.state === "installed")
            step.settings.setEngine(step.settings.runtimePath, step.models.pathOf(v.file), step.settings.contextTokens)
        else if (v.state !== "downloading" && v.state !== "verifying")
            step.models.download(v.key)
        step.chosen(v.key)
    }

    Label {
        text: qsTr("Choose your first model")
        font.pixelSize: 24
        font.weight: Font.DemiBold
        color: Theme.text
    }
    Label {
        Layout.fillWidth: true
        Layout.topMargin: -8
        text: qsTr("The ones that fit your card come first. It starts downloading as soon as you pick it; you can carry on meanwhile.")
        wrapMode: Text.WordWrap
        font.pixelSize: 14
        color: Theme.textMuted
    }
    // La tarjeta gráfica, en un aviso del acento.
    Rectangle {
        objectName: "welcomeGpu"
        visible: step.models.vramGb > 0
        Layout.fillWidth: true
        implicitHeight: gpuText.implicitHeight + 20
        radius: 12
        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.10)
        border.width: 1
        border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30)
        Label {
            id: gpuText
            anchors.fill: parent
            anchors.margins: 10
            anchors.leftMargin: 14
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Your card: %1 · %2 GB").arg(step.models.gpuName).arg(Helpers.number(Math.round(step.models.vramGb * 10) / 10))
            elide: Text.ElideRight
            font.pixelSize: 13
            color: Theme.text
        }
    }
    // Sin catálogo (sin Internet, o aún llegando).
    Label {
        objectName: "welcomeCatalogNote"
        visible: step.offers.length === 0
        Layout.fillWidth: true
        text: step.models.catalogState === "error"
              ? qsTr("The model catalog can't be reached. You can give a model you already have, or choose one later in Settings.")
              : qsTr("Loading the catalog…")
        wrapMode: Text.WordWrap
        font.pixelSize: 13
        color: Theme.textMuted
    }

    Repeater {
        model: step.offers
        AbstractButton {
            id: card
            required property var modelData
            readonly property var m: modelData.model
            readonly property var v: modelData.variant
            readonly property bool picked: step.chosenKey === v.key
                || step.chosenKey === "" && v.state === "installed"
                   && Helpers.samePath(step.models.pathOf(v.file), step.settings.modelPath)
            readonly property bool busy: v.state === "downloading" || v.state === "verifying"
            readonly property real got: Helpers.received(step.models.progress, v)
            objectName: "welcomeModel_" + m.id
            Layout.fillWidth: true
            enabled: m.fits || v.state === "installed"
            opacity: enabled ? 1 : 0.45
            hoverEnabled: true
            onClicked: step.choose(modelData)
            Accessible.name: m.name
            implicitHeight: row.implicitHeight + 28
            background: Rectangle {
                radius: 14
                color: card.hovered && card.enabled ? Theme.surface : Theme.card
                border.width: card.picked ? 2 : 1
                border.color: card.picked ? Theme.accent : Theme.hairline
            }
            contentItem: RowLayout {
                id: row
                anchors.fill: parent
                anchors.margins: 14
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 14
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        text: card.m.name
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 6
                        Repeater {
                            model: {
                                const tags = []
                                if (card.v.key === step.recommendedKey)
                                    tags.push({ text: qsTr("Recommended"), strong: true })
                                if (card.v.state === "installed")
                                    tags.push({ text: qsTr("Already on this computer"), strong: false })
                                if (card.m.vision)
                                    tags.push({ text: qsTr("Sees images"), strong: false })
                                if (card.m.tools)
                                    tags.push({ text: qsTr("Web"), strong: false })
                                if (card.m.thinking)
                                    tags.push({ text: qsTr("Reasons"), strong: false })
                                if (!card.m.fits && step.models.vramGb > 0)
                                    tags.push({ text: qsTr("Doesn't fit in %1 GB").arg(Math.round(step.models.vramGb)), strong: false })
                                return tags
                            }
                            Rectangle {
                                required property var modelData
                                implicitWidth: tag.implicitWidth + 16
                                implicitHeight: tag.implicitHeight + 4
                                radius: height / 2
                                color: modelData.strong ? Theme.accent : Theme.surface
                                Label {
                                    id: tag
                                    anchors.centerIn: parent
                                    text: modelData.text
                                    font.pixelSize: 11
                                    font.weight: modelData.strong ? Font.DemiBold : Font.Normal
                                    color: modelData.strong ? Theme.accentText : Theme.textSoft
                                }
                            }
                        }
                    }
                    // Por qué no se pudo bajar (no hay sitio en el disco, sin conexión…).
                    Label {
                        objectName: "welcomeModelError"
                        visible: card.v.error !== undefined && card.v.error !== ""
                        Layout.fillWidth: true
                        text: card.v.error || ""
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        color: Theme.danger
                    }
                }
                // Mientras baja, la barra; si no, su escalón y lo que ocupa.
                DownloadProgress {
                    visible: card.busy || card.v.state === "paused"
                    Layout.fillWidth: false
                    Layout.preferredWidth: 120
                    fraction: card.got / Math.max(1, card.v.size)
                }
                Label {
                    visible: !card.busy && card.v.state !== "paused"
                    text: (card.v.quantization !== "" ? card.v.quantization + " · " : "") + Helpers.gigabytes(card.v.size)
                    font.pixelSize: 13
                    color: Theme.textMuted
                }
            }
        }
    }

    // Un .hnf que ya se tenga.
    Label {
        objectName: "welcomeHaveModel"
        text: qsTr("I already have a .hnf model")
        font.pixelSize: 13
        font.underline: true
        color: haveArea.containsMouse ? Theme.text : Theme.textMuted
        MouseArea {
            id: haveArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: modelDialog.open()
        }
    }
    FileDialog {
        id: modelDialog
        title: qsTr("Choose the model")
        nameFilters: [qsTr("HNF models") + " (*.hnf)", qsTr("All files") + " (*)"]
        onAccepted: {
            const path = step.settings.localPath(selectedFile)
            if (step.models.kindOf(path) === "image")
                return
            step.settings.setEngine(step.settings.runtimePath, path, step.settings.contextTokens)
            step.chosen("")
        }
    }
}
