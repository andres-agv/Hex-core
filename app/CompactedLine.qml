import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// El aviso de que ahí se compactó la conversación: una raya fina con lo que pasó.
// Lo de encima sigue en pantalla; el modelo sigue con su resumen de lo más antiguo.
RowLayout {
    objectName: "compacted"
    spacing: 12

    Rectangle {
        Layout.fillWidth: true
        Layout.minimumWidth: 16
        implicitHeight: 1
        color: Theme.surfaceHover
    }
    Label {
        text: qsTr("Conversation compacted: the model goes on with a summary of the oldest messages")
        font.pixelSize: Theme.fontSmall
        color: Theme.textDim
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        Layout.maximumWidth: parent.width - 56
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.minimumWidth: 16
        implicitHeight: 1
        color: Theme.surfaceHover
    }
}
