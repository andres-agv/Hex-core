import QtQuick
import QtQuick.Controls
import QtQuick.Window

// Los tres botones de la ventana (minimizar, maximizar o restaurar, cerrar),
// dibujados aquí para que sigan el tema: van pegados a la esquina de arriba a
// la derecha y ocupan todo el alto de la barra.
Row {
    id: buttons
    required property Window target
    // La esquina de la ventana, que es la del botón de cerrar.
    property real cornerRadius: 0
    readonly property bool maximized: target.visibility === Window.Maximized
    // El trazo de los signos: un píxel de pantalla, se vea a la escala que se vea.
    readonly property real stroke: 1

    component FrameButton: AbstractButton {
        id: button
        // El de cerrar se pone rojo.
        property bool closes: false
        property string hint: ""
        readonly property color ink: closes && hovered ? "#ffffff" : hovered ? Theme.text : Theme.textSoft
        implicitWidth: 44
        implicitHeight: Theme.barHeight
        focusPolicy: Qt.NoFocus
        Accessible.name: hint
        ToolTip.text: hint
        ToolTip.visible: hovered
        ToolTip.delay: 900
        background: Rectangle {
            topRightRadius: button.closes ? buttons.cornerRadius : 0
            color: !button.hovered ? "transparent"
                 : button.closes ? (button.pressed ? "#a3271b" : "#c42b1c")
                 : button.pressed ? Theme.controlHover : Theme.surfaceHover
        }
    }

    FrameButton {
        objectName: "windowMinimize"
        hint: qsTr("Minimize")
        onClicked: buttons.target.showMinimized()
        contentItem: Item {
            Rectangle {
                anchors.centerIn: parent
                width: 10
                height: buttons.stroke
                color: parent.parent.ink
            }
        }
    }
    FrameButton {
        objectName: "windowMaximize"
        hint: buttons.maximized ? qsTr("Restore") : qsTr("Maximize")
        onClicked: buttons.maximized ? buttons.target.showNormal() : buttons.target.showMaximized()
        contentItem: Item {
            id: box
            readonly property color ink: parent.ink
            // Maximizada: dos cuadros, el de atrás asomando arriba a la derecha.
            Rectangle {
                visible: buttons.maximized
                x: Math.round(parent.width / 2) - 3
                y: Math.round(parent.height / 2) - 6
                width: 9
                height: 9
                radius: 2
                color: "transparent"
                border.width: buttons.stroke
                border.color: box.ink
            }
            Rectangle {
                x: Math.round(parent.width / 2) - (buttons.maximized ? 6 : 5)
                y: Math.round(parent.height / 2) - (buttons.maximized ? 3 : 5)
                width: buttons.maximized ? 9 : 10
                height: width
                radius: 2
                // Tapa el cuadro de atrás con el fondo que tenga el botón.
                color: !buttons.maximized ? "transparent"
                     : parent.parent.hovered ? parent.parent.background.color : Theme.sidebar
                border.width: buttons.stroke
                border.color: box.ink
            }
        }
    }
    FrameButton {
        objectName: "windowClose"
        closes: true
        hint: qsTr("Close")
        onClicked: buttons.target.close()
        contentItem: Item {
            HxIcon {
                anchors.centerIn: parent
                name: "x"
                size: 15
                tone: parent.parent.ink
            }
        }
    }
}
