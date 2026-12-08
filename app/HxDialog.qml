import QtQuick
import QtQuick.Controls

// Un diálogo de confirmación: una tarjeta redondeada con su título, el texto
// y los botones abajo a la derecha (el `footer`, un DialogButtonBox).
Dialog {
    id: dialog
    modal: true
    padding: 20
    topPadding: 8
    bottomPadding: 4
    font.pixelSize: Theme.fontSettings + 1
    background: Rectangle {
        color: Theme.card
        radius: Theme.radius + 4
        border.width: 1
        border.color: Theme.hairline
    }
    // De alto fijo: un Label suelto aquí hacía un bucle de tamaños con el
    // diálogo cuando su padre es la vista de los ajustes.
    header: Item {
        implicitHeight: 44
        Label {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            anchors.topMargin: 16
            text: dialog.title
            font.pixelSize: Theme.fontSize + 2
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
        }
    }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }
    // El pie de cada diálogo, sin el fondo de Fusion.
    onFooterChanged: if (footer) {
        footer.background = null
        footer.padding = 16
        footer.leftPadding = 20
        footer.rightPadding = 20
        footer.spacing = 8
    }
}
