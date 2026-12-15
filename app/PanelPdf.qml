import QtQuick
import QtQuick.Controls
import QtQuick.Pdf

// Un PDF en el panel lateral: sus páginas una debajo de otra, a lo ancho del
// panel de entrada, con el tamaño y la página abajo.
Item {
    id: view
    property string path: ""
    // Ajustado al ancho: sigue al panel cuando cambia de ancho, hasta que la
    // persona elige otro tamaño.
    property bool fitted: true
    property bool fitting: false
    // La tabla de páginas de dentro de PdfMultiPageView, que Qt no da.
    property var table: null
    function reload() {
        document.source = ""
        document.source = Helpers.localFile(path)
    }
    function fit() {
        if (document.status !== PdfDocument.Ready || pages.width <= 0 || document.maxPageWidth <= 0)
            return
        // Por la página más ancha, no por la primera: en un escaneo no miden
        // todas igual y las otras se saldrían.
        fitting = true
        pages.renderScale = Math.max(0.1, (pages.width - 28) / document.maxPageWidth)
        fitting = false
        fitted = true
        Qt.callLater(settle)
    }
    function settle() {
        if (!table)
            return
        table.forceLayout()
        if (fitted)
            table.contentX = table.originX
    }
    // Qt hace la columna siempre más ancha que la vista (le suma la barra) y
    // la página se mueve de lado aunque quepa. Aquí, solo si no cabe.
    function tameTable() {
        for (const child of pages.children) {
            if (child.columnWidthProvider !== undefined) {
                table = child
                child.columnWidthProvider = () => Math.max(child.width, document.maxPageWidth * pages.renderScale)
                return
            }
        }
    }

    PdfDocument {
        id: document
        source: Helpers.localFile(view.path)
        onStatusChanged: if (document.status === PdfDocument.Ready) Qt.callLater(view.fit)
    }
    PdfMultiPageView {
        id: pages
        objectName: "panelPdf"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: bar.top
        document: document
        clip: true
        Component.onCompleted: view.tameTable()
        onWidthChanged: if (view.fitted) Qt.callLater(view.fit)
        onRenderScaleChanged: {
            if (!view.fitting)
                view.fitted = false
            Qt.callLater(view.settle)
        }
    }
    Label {
        objectName: "panelPdfError"
        anchors.centerIn: pages
        visible: document.status === PdfDocument.Error
        text: qsTr("This PDF could not be opened.")
        color: Theme.textMuted
    }
    Row {
        id: bar
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        height: 34
        spacing: 4
        HxButton {
            anchors.verticalCenter: parent.verticalCenter
            kind: "quiet"
            padding: 4
            hint: qsTr("Smaller")
            contentItem: HxIcon { name: "minus"; size: 15; tone: Theme.textSoft }
            onClicked: pages.renderScale = Math.max(0.2, pages.renderScale / 1.2)
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: 46
            horizontalAlignment: Text.AlignHCenter
            text: Math.round(pages.renderScale * 100) + " %"
            font.pixelSize: Theme.fontSmall
            color: Theme.textSoft
        }
        HxButton {
            anchors.verticalCenter: parent.verticalCenter
            kind: "quiet"
            padding: 4
            hint: qsTr("Larger")
            contentItem: HxIcon { name: "plus"; size: 15; tone: Theme.textSoft }
            onClicked: pages.renderScale = Math.min(5, pages.renderScale * 1.2)
        }
        HxButton {
            anchors.verticalCenter: parent.verticalCenter
            kind: "quiet"
            padding: 4
            leftPadding: 8
            rightPadding: 8
            font.pixelSize: Theme.fontSmall
            text: qsTr("Fit width")
            onClicked: view.fit()
        }
        Label {
            objectName: "panelPdfPage"
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 8
            visible: document.pageCount > 0
            text: qsTr("%1 of %2").arg(pages.currentPage + 1).arg(document.pageCount)
            font.pixelSize: Theme.fontSmall
            color: Theme.textMuted
        }
    }
}
