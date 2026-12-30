import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Lo que avisa un observador, en el sitio donde iría un mensaje de la persona: no
// lo escribió ella, así que va sin burbuja, con el ojo de los observadores. Debajo,
// lo que el agente hizo con ello.
RowLayout {
    id: line
    objectName: "watcherLine"
    property string text
    spacing: 10

    HxIcon {
        Layout.alignment: Qt.AlignTop
        Layout.topMargin: 2
        name: "eye"
        size: 16
        tone: Theme.accent
    }
    Label {
        Layout.fillWidth: true
        text: line.text
        textFormat: Text.PlainText
        font.pixelSize: Theme.fontSmall + 1
        color: Theme.textSoft
        wrapMode: Text.Wrap
        Accessible.name: qsTr("A watcher says: %1").arg(line.text)
    }
}
