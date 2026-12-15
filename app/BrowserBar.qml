import QtQuick
import QtQuick.Controls

// La barra del navegador del panel: atrás, adelante y la dirección. Solo
// enseña y avisa; quien navega es `PanelWeb`.
Item {
    id: bar
    property string address: ""
    property bool canGoBack: false
    property bool canGoForward: false
    // De 0 a 1 mientras carga; 1, ya está.
    property real progress: 1
    signal backRequested()
    signal forwardRequested()
    // Lo que ha escrito la persona, tal cual.
    signal addressTyped(string text)
    implicitHeight: 40

    onAddressChanged: if (!field.activeFocus) field.text = address

    Row {
        id: arrows
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        HxButton {
            objectName: "browserBack"
            kind: "quiet"
            padding: 5
            leftPadding: 5
            rightPadding: 5
            enabled: bar.canGoBack
            hint: qsTr("Back")
            contentItem: HxIcon { name: "arrow-left"; size: 15; tone: bar.canGoBack ? Theme.textSoft : Theme.textDim }
            onClicked: bar.backRequested()
        }
        HxButton {
            objectName: "browserForward"
            kind: "quiet"
            padding: 5
            leftPadding: 5
            rightPadding: 5
            enabled: bar.canGoForward
            hint: qsTr("Forward")
            contentItem: HxIcon { name: "arrow-right"; size: 15; tone: bar.canGoForward ? Theme.textSoft : Theme.textDim }
            onClicked: bar.forwardRequested()
        }
    }
    HxField {
        id: field
        objectName: "browserAddress"
        anchors.left: arrows.right
        anchors.leftMargin: 6
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        height: 28
        padding: 4
        font.pixelSize: Theme.fontSmall
        placeholderText: qsTr("Address or search")
        Accessible.name: placeholderText
        inputMethodHints: Qt.ImhNoPredictiveText
        onActiveFocusChanged: {
            if (activeFocus) {
                selectAll()
            } else {
                // Lo que se quede a medias no se confunde con dónde se está.
                text = bar.address
                cursorPosition = 0
            }
        }
        onAccepted: {
            const asked = text
            focus = false
            bar.addressTyped(asked)
        }
        Keys.onEscapePressed: focus = false
    }
    Rectangle {
        objectName: "browserProgress"
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        height: 2
        width: parent.width * bar.progress
        visible: bar.progress < 1
        color: Theme.accent
    }
}
