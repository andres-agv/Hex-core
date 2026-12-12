import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import HexCore.Backend

// Lo que hay cargado, de un vistazo, al principio de Motor y modelo: el
// modelo con su estado y, debajo, la velocidad, el contexto, la tarjeta
// gráfica y el modelo de imagen.
Rectangle {
    id: hero
    required property ChatSession chat
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engineManager
    property string modelName: ""
    property string imageModelName: ""

    readonly property bool loaded: chat.architecture !== ""
    readonly property color stateColor: chat.state === ChatSession.Failed ? Theme.danger
        : !settings.activeConfigured || chat.asleep || chat.state === ChatSession.Loading ? Theme.textSoft : Theme.accent

    function stateText() {
        if (!hero.settings.activeConfigured)
            return qsTr("Not set up")
        switch (hero.chat.state) {
        case ChatSession.Loading: return qsTr("Loading…")
        case ChatSession.Generating: return qsTr("Answering…")
        case ChatSession.Failed: return qsTr("Failed")
        case ChatSession.Ready: return hero.chat.asleep ? qsTr("Resting") : qsTr("Ready")
        }
        return ""
    }
    // El motor y lo que sabe hacer el modelo, en una línea.
    function detailText() {
        if (hero.chat.state === ChatSession.Failed && hero.chat.error !== "")
            return hero.chat.error
        if (!hero.settings.activeConfigured)
            return qsTr("Choose the engine and a chat model below.")
        const installed = hero.engineManager.installedVersion !== ""
            && Helpers.samePath(hero.engineManager.installedRuntime, hero.settings.runtimePath)
        const parts = [installed ? qsTr("Héctor engine %1").arg(hero.engineManager.installedVersion)
                                 : hero.settings.runtimePath.replace(/\\/g, "/").split("/").pop()]
        if (hero.loaded) {
            const can = []
            if (hero.chat.vision) can.push(qsTr("vision"))
            if (hero.chat.webAvailable) can.push(qsTr("tools"))
            if (hero.chat.canThink) can.push(qsTr("thinking"))
            parts.push(can.length > 0 ? can.join(", ") : qsTr("text only"))
        }
        return parts.join(" · ")
    }
    function tokenCount(n) {
        return n < 1000 ? String(n) : (n / 1000).toLocaleString(Qt.locale(), "f", 1) + "k"
    }

    Layout.fillWidth: true
    Layout.topMargin: 22
    implicitHeight: heroColumn.implicitHeight
    radius: Theme.panelRadius
    color: Theme.card
    border.width: 1
    border.color: Theme.light ? Theme.hairline : Qt.rgba(1, 1, 1, 0.07)

    ColumnLayout {
        id: heroColumn
        width: parent.width
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            spacing: 18
            Rectangle {
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48
                radius: 14
                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.08)
                border.width: 1
                border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
                // El caballo de Héctor, el motor, del color del texto.
                Image {
                    id: engineLogo
                    anchors.centerIn: parent
                    width: 30
                    height: 30
                    source: "assets/hector.png"
                    sourceSize: Qt.size(60, 60)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    visible: false
                }
                MultiEffect {
                    anchors.fill: engineLogo
                    source: engineLogo
                    colorization: 1
                    colorizationColor: Theme.text
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                // El nombre entero si cabe, con el estado justo detrás.
                Row {
                    Layout.fillWidth: true
                    spacing: 10
                    Label {
                        objectName: "heroModel"
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - heroBadge.width - parent.spacing)
                        text: hero.modelName !== "" ? hero.modelName : qsTr("No model loaded")
                        elide: Text.ElideRight
                        font.pixelSize: Theme.fontSize + 3
                        font.weight: Font.DemiBold
                        color: hero.modelName !== "" ? Theme.text : Theme.textMuted
                    }
                    // El estado, en una píldora con su punto.
                    Rectangle {
                        id: heroBadge
                        anchors.verticalCenter: parent.verticalCenter
                        implicitWidth: badgeRow.implicitWidth + 18
                        implicitHeight: badgeRow.implicitHeight + 6
                        radius: height / 2
                        color: Qt.rgba(hero.stateColor.r, hero.stateColor.g, hero.stateColor.b, 0.10)
                        border.width: 1
                        border.color: Qt.rgba(hero.stateColor.r, hero.stateColor.g, hero.stateColor.b, 0.35)
                        Row {
                            id: badgeRow
                            anchors.centerIn: parent
                            spacing: 6
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 6
                                height: 6
                                radius: 3
                                color: hero.stateColor
                            }
                            Label {
                                objectName: "heroState"
                                text: hero.stateText()
                                font.pixelSize: Theme.fontSmall
                                color: hero.stateColor
                            }
                        }
                    }
                }
                Label {
                    objectName: "heroDetail"
                    Layout.fillWidth: true
                    text: hero.detailText()
                    elide: Text.ElideMiddle
                    font.pixelSize: Theme.fontSettings
                    color: hero.chat.state === ChatSession.Failed ? Theme.danger : Theme.textMuted
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.hairline
        }
        // Las cifras, en cuatro columnas iguales.
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Repeater {
                model: [
                    { name: qsTr("Speed"),
                      value: hero.chat.tokensPerSecond > 0 ? qsTr("%1 tok/s").arg(Math.round(hero.chat.tokensPerSecond)) : "—",
                      meter: -1 },
                    { name: qsTr("Context"),
                      value: hero.chat.contextLength > 0
                          ? hero.tokenCount(hero.chat.contextUsed) + " / " + hero.tokenCount(hero.chat.contextLength) : "—",
                      meter: hero.chat.contextLength > 0 ? hero.chat.contextUsed / hero.chat.contextLength : -1 },
                    { name: qsTr("Graphics card"),
                      value: hero.models.vramGb > 0
                          ? qsTr("%1 GB").arg(hero.models.vramGb.toLocaleString(Qt.locale(), "f", 1)) : "—",
                      hint: hero.models.gpuName, meter: -1 },
                    { name: qsTr("Images"),
                      value: hero.imageModelName !== "" ? hero.imageModelName : qsTr("None"),
                      hint: hero.imageModelName, meter: -1 }
                ]
                Item {
                    id: stat
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 1
                    implicitHeight: statColumn.implicitHeight + 28
                    Rectangle {
                        visible: stat.index > 0
                        width: 1
                        height: parent.height
                        color: Theme.hairline
                    }
                    ColumnLayout {
                        id: statColumn
                        x: 20
                        y: 14
                        width: parent.width - 40
                        spacing: 4
                        Label {
                            text: stat.modelData.name.toUpperCase()
                            font.pixelSize: Theme.fontSmall - 1
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.2
                            color: Theme.textDim
                        }
                        Label {
                            Layout.fillWidth: true
                            text: stat.modelData.value
                            elide: Text.ElideRight
                            font.pixelSize: Theme.fontSize + 2
                            font.weight: Font.Medium
                            font.features: { "tnum": 1 }
                            color: Theme.text
                            ToolTip.text: stat.modelData.hint || ""
                            ToolTip.visible: (stat.modelData.hint || "") !== "" && statHover.hovered
                            ToolTip.delay: 600
                            HoverHandler { id: statHover }
                        }
                        Rectangle {
                            visible: stat.modelData.meter >= 0
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            Layout.preferredHeight: 4
                            radius: 2
                            color: Theme.control
                            Rectangle {
                                width: parent.width * Math.min(1, Math.max(0, stat.modelData.meter))
                                height: parent.height
                                radius: 2
                                color: Theme.accent
                            }
                        }
                    }
                }
            }
        }
    }
}
