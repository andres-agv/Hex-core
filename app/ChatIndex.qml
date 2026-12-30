import QtQuick
import QtQuick.Controls

// El índice de la conversación, en el margen derecho: una raya por cada
// mensaje de la persona, en el orden en que van. La del trozo que se está
// leyendo, más larga y del acento. Encima de una raya, el principio del mensaje;
// pulsarla lleva a él. Solo con dos mensajes o más.
Item {
    id: rail
    // La lista de mensajes que recorre.
    required property ListView view
    // El modelo de los mensajes (el de la lista).
    required property var messages

    // Cuántos mensajes hay de la persona: se cuentan las rayas que se ven.
    property int marks: 0
    // El mensaje que se está leyendo: el de arriba de la vista (un poco por
    // debajo del borde, que es donde se lee).
    readonly property int current: {
        view.contentY;
        view.count;
        const y = view.contentY + Math.min(120, view.height * 0.25);
        const at = view.indexAt(view.width / 2, y);
        return at >= 0 ? at : view.indexAt(view.width / 2, y + view.spacing);
    }
    // Lo alto: unas 16 px por mensaje de la persona, sin pasar de la lista.
    readonly property real span: Math.max(0, Math.min(view.height - 120, marks * 16))

    width: 28
    height: span + 16
    visible: marks >= 2

    Repeater {
        id: repeater
        model: rail.messages
        delegate: Item {
            id: mark
            required property int index
            required property string role
            required property string text
            required property string note
            // Lo que avisa un observador no lo escribió la persona.
            readonly property bool mine: role === "user" && note !== "watcher"
            // El trozo de este mensaje: él y la respuesta que le sigue.
            readonly property bool reading: rail.current >= index && rail.current <= index + 1
            visible: mine
            width: rail.width
            height: 12
            y: 8 + (rail.view.count > 1 ? index / (rail.view.count - 1) : 0) * rail.span - height / 2
            // Contada una vez: el cambio de mine puede llegar también al nacer.
            property bool counted: false
            function count() {
                if (mine === counted)
                    return;
                counted = mine;
                rail.marks += mine ? 1 : -1;
            }
            // Lleva la conversación a este mensaje.
            function jump() {
                rail.view.following = false;
                rail.view.positionViewAtIndex(index, ListView.Beginning);
            }
            onMineChanged: count()
            Component.onCompleted: count()
            Component.onDestruction: if (counted) rail.marks -= 1

            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: mark.reading || area.containsMouse ? 16 : 9
                height: 2
                radius: 1
                color: mark.reading ? Theme.accent : area.containsMouse ? Theme.textSoft : Theme.textDim
                Behavior on width { NumberAnimation { duration: 120 } }
            }
            MouseArea {
                id: area
                objectName: "chatIndexMark"
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: mark.jump()
            }
            ToolTip {
                id: hint
                visible: area.containsMouse
                delay: 150
                // A la izquierda de la raya, hacia el texto.
                x: -implicitWidth - 4
                y: (mark.height - implicitHeight) / 2
                // El principio del mensaje, en una línea.
                text: {
                    const line = mark.text.replace(/\s+/g, " ").trim();
                    return line.length > 70 ? line.slice(0, 70) + "…" : (line === "" ? qsTr("(image or file)") : line);
                }
                // Con los colores del tema: Fusion le pone de borde el color
                // del texto, una raya blanca en los temas oscuros.
                contentItem: Label {
                    text: hint.text
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                }
                background: Rectangle {
                    color: Theme.card
                    border.color: Theme.hairline
                    radius: 8
                }
            }
        }
    }
}
