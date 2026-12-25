import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// El Estudio: a la izquierda lo que se pide (`StudioForm`) y a la derecha lo que
// salió (`StudioResult`). La cola y lo hecho van en la barra lateral. Si no
// caben las dos mitades, una cada vez: el formulario mientras se pide y el
// resultado al generar o al elegir algo de la lista.
Item {
    id: view
    required property StudioState studio
    required property FileActions fileActions
    readonly property bool narrow: width < 620

    RowLayout {
        anchors.fill: parent
        spacing: 0
        StudioForm {
            studio: view.studio
            // Su ancho no depende de lo que lleve dentro.
            visible: !view.narrow || view.studio.editing
            readonly property real room: view.narrow ? view.width : Math.min(360, view.width * 0.46)
            Layout.minimumWidth: room
            Layout.maximumWidth: room
            Layout.preferredWidth: room
            Layout.fillHeight: true
        }
        Rectangle {
            visible: !view.narrow
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: Theme.panelEdge
        }
        StudioResult {
            visible: !view.narrow || !view.studio.editing
            compact: view.width < 860
            Layout.minimumWidth: 0
            studio: view.studio
            fileActions: view.fileActions
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 20
            Layout.topMargin: 16
            Layout.bottomMargin: 14
        }
    }
}
