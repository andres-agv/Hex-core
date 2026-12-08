import QtQuick
import QtQuick.Controls

// Un desplegable de los ajustes: redondeado como los botones de las tarjetas
// y con la lista en una tarjeta flotante, la opción elegida marcada.
ComboBox {
    id: combo
    // La opción que dicen los ajustes. Se da aquí y no en currentIndex: cuando
    // cambia la lista (el catálogo llega después y renombra un modelo), el
    // ComboBox vuelve solo a la primera sin pasar por el enlace, y se quedaba
    // en «Ninguno» con el modelo elegido. follow() lo vuelve a atar.
    property int chosenIndex: 0
    currentIndex: chosenIndex
    function follow() {
        currentIndex = Qt.binding(() => combo.chosenIndex)
    }
    onModelChanged: Qt.callLater(combo.follow)
    onCountChanged: Qt.callLater(combo.follow)
    implicitHeight: 32
    font.pixelSize: Theme.fontSettings
    leftPadding: 12
    rightPadding: 12 + 16 + 8
    background: Rectangle {
        radius: Theme.radius
        color: combo.hovered || combo.popup.visible ? Theme.controlHover : Theme.control
    }
    contentItem: Label {
        text: combo.displayText
        font: combo.font
        color: combo.enabled ? Theme.text : Theme.textDim
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    indicator: HxIcon {
        x: combo.width - width - 12
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron-down"
        size: 16
        tone: Theme.textMuted
        rotation: combo.popup.visible ? 180 : 0
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        required property var modelData
        readonly property bool chosen: index === combo.currentIndex
        width: ListView.view ? ListView.view.width : implicitWidth
        implicitHeight: 32
        leftPadding: 10
        rightPadding: 10
        highlighted: combo.highlightedIndex === index
        contentItem: Label {
            text: combo.textRole !== "" ? option.modelData[combo.textRole] : option.modelData
            font: combo.font
            color: option.chosen ? Theme.text : Theme.textSoft
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: Theme.radius - 2
            color: option.chosen ? Theme.controlHover
                 : option.highlighted || option.hovered ? Theme.surfaceHover : "transparent"
        }
    }
    popup: Popup {
        y: combo.height + 4
        width: combo.width
        padding: 4
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 320)
        contentItem: ListView {
            clip: true
            spacing: 2
            implicitHeight: contentHeight
            model: combo.popup.visible ? combo.delegateModel : null
            currentIndex: combo.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            color: Theme.surface
            radius: Theme.radius + 2
            border.width: 1
            border.color: Theme.surfaceHover
        }
    }
}
