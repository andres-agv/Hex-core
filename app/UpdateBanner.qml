import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Arriba del todo, en el chat y en Ajustes: hay una versión nueva de Hex o del
// motor. Hex la busca solo al arrancar; «Ver» lleva a Ajustes › Actualizaciones.
Rectangle {
    id: banner
    required property AppUpdater updater
    required property EngineManager engines
    // Hay un motor más nuevo que el instalado.
    property bool engineUpdate: false
    // Se cerró: no vuelve hasta el próximo arranque.
    property bool closed: false
    // Ya se está en Ajustes › Actualizaciones: sobra el botón de ir.
    property bool onUpdatesPage: false
    signal showRequested()
    signal closeRequested()

    function updateText() {
        if (updater.updateAvailable && engineUpdate)
            return qsTr("New versions: Hex %1 and the Héctor engine %2")
                .arg(updater.available.version || "").arg(engines.available.version || "")
        if (updater.updateAvailable)
            return qsTr("New version of Hex: %1").arg(updater.available.version || "")
        return qsTr("New version of the Héctor engine: %1").arg(engines.available.version || "")
    }

    objectName: "updateBanner"
    visible: (updater.updateAvailable || engineUpdate) && !closed
    Layout.fillWidth: true
    implicitHeight: visible ? 40 : 0
    color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Theme.light ? 0.14 : 0.12)
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 10
        spacing: 10
        HxIcon {
            name: "refresh-cw"
            tone: Theme.accent
        }
        Label {
            objectName: "updateBannerText"
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: banner.updateText()
            color: Theme.text
            font.pixelSize: Theme.fontSmall + 1
        }
        HxButton {
            objectName: "updateBannerShow"
            visible: !banner.onUpdatesPage
            kind: "accent"
            text: qsTr("See the update")
            font.pixelSize: Theme.fontSmall
            padding: 5
            leftPadding: 12
            rightPadding: 12
            onClicked: banner.showRequested()
        }
        HxButton {
            objectName: "updateBannerClose"
            kind: "quiet"
            text: "✕"
            font.pixelSize: Theme.fontSmall
            padding: 5
            leftPadding: 10
            rightPadding: 10
            Accessible.name: qsTr("Close")
            ToolTip.text: qsTr("Hide until the next start")
            ToolTip.visible: hovered
            ToolTip.delay: 500
            onClicked: banner.closeRequested()
        }
    }
}
