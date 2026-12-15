import QtQuick

// Una imagen en el panel lateral, entera.
PanelView {
    id: view
    function reload() {
        picture.source = ""
        picture.source = Helpers.localFile(location)
    }
    Component.onCompleted: reload()
    Image {
        id: picture
        objectName: "panelImage"
        anchors.fill: parent
        anchors.margins: 12
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: false
        mipmap: true
    }
}
