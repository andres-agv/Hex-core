import QtQuick
import QtQuick.Controls

// Un fichero que Hex no sabe enseñar: se dice, y se ofrece su programa.
PanelView {
    id: view
    Column {
        anchors.centerIn: parent
        width: parent.width - 48
        spacing: 12
        Label {
            objectName: "panelNoView"
            width: parent.width
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Hex cannot show this kind of file here.")
            color: Theme.textMuted
        }
        HxButton {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Open with its program")
            onClicked: view.fileActions.openOutside(view.location)
        }
    }
}
