import QtQuick
import QtQuick.Controls
import QtWebEngine
import HexCore.Backend

// Una página de Internet en el panel lateral: un navegador para consultar, no
// para quedarse a vivir. Lo que puede pedir lo dice `WebGuard`; cámara,
// micrófono, ubicación y avisos, nunca. Como `PanelHtml`, este fichero solo se
// carga cuando hace falta: importa el navegador entero.
PanelView {
    id: view
    // El archivo que la página quiere que se baje, hasta que se conteste.
    property var offered: null
    function reload() {
        web.reload()
    }
    function go(text) {
        const address = Links.typed(text)
        if (address.toString() === "")
            return
        WebGuard.trust(web.profile, address)
        web.url = address
        web.forceActiveFocus()
    }

    BrowserBar {
        id: bar
        anchors.left: parent.left
        anchors.right: parent.right
        address: web.url
        canGoBack: web.canGoBack
        canGoForward: web.canGoForward
        progress: web.loading ? Math.max(0.05, web.loadProgress / 100) : 1
        onBackRequested: web.goBack()
        onForwardRequested: web.goForward()
        onAddressTyped: text => view.go(text)
    }

    // ---- Un archivo para bajar: se pregunta; nada se baja solo ----
    Rectangle {
        id: offer
        objectName: "browserDownload"
        // Lo baja Hex con el mismo guardar de siempre, que solo sabe de
        // direcciones; lo que la página lleva dentro, el navegador de fuera.
        readonly property bool savable: view.offered !== null && Links.isPublicPage(view.offered.url)
        readonly property string note: view.offered ? view.fileActions.downloadNotes[view.offered.url] || "" : ""
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: bar.bottom
        visible: view.offered !== null
        height: view.offered !== null ? 38 : 0
        color: Theme.surface
        Label {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.right: choices.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideMiddle
            font.pixelSize: Theme.fontSmall
            color: Theme.textSoft
            text: !view.offered ? ""
                : offer.note !== "" ? offer.note
                : offer.savable ? qsTr("This page offers a file: %1").arg(view.offered.name)
                : qsTr("%1 can only be downloaded from your browser.").arg(view.offered.name)
        }
        Row {
            id: choices
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            HxButton {
                objectName: "browserSave"
                visible: offer.savable
                kind: "quiet"
                font.pixelSize: Theme.fontSmall
                text: qsTr("Save…")
                onClicked: view.fileActions.askToSave(view.offered.url, view.offered.name)
            }
            HxButton {
                kind: "quiet"
                padding: 5
                hint: qsTr("Close")
                contentItem: HxIcon { name: "x"; size: 13; tone: Theme.textDim }
                onClicked: view.offered = null
            }
        }
    }
    Connections {
        target: web.profile
        // Sin aceptarla, la descarga se queda en nada.
        function onDownloadRequested(download) {
            if (download.view === web)
                view.offered = { url: download.url.toString(), name: download.suggestedFileName }
        }
    }

    WebEngineView {
        id: web
        objectName: "panelBrowser"
        property string pointed: ""
        onLinkHovered: link => pointed = link.toString()
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: offer.bottom
        anchors.bottom: parent.bottom
        profile: WebGuard.browserProfile(view)
        backgroundColor: "white"
        // Detrás de otra pestaña se para, si no está sonando.
        lifecycleState: visible || recommendedState === WebEngineView.LifecycleState.Active
                        ? WebEngineView.LifecycleState.Active : WebEngineView.LifecycleState.Frozen
        settings.localContentCanAccessFileUrls: false
        settings.javascriptCanAccessClipboard: false
        settings.javascriptCanPaste: false
        settings.screenCaptureEnabled: false
        settings.webRTCPublicInterfacesOnly: true
        settings.unknownUrlSchemePolicy: WebEngineSettings.DisallowUnknownUrlSchemes
        // Un PDF enlazado se ve en la misma pestaña.
        settings.pluginsEnabled: true
        settings.pdfViewerEnabled: true
        onUrlChanged: view.moved(url, title)
        onTitleChanged: view.moved(url, title)
        onNavigationRequested: request => {
            const target = request.url.toString()
            // Otra página: lo que ofrecía la de antes ya no viene a cuento.
            if (request.isMainFrame && /^https?:/i.test(target))
                view.offered = null
            // Un correo, en su programa y solo si es el enlace que se señala
            // (ver `PanelHtml`).
            if (/^mailto:/i.test(target)) {
                request.reject()
                if (target === pointed)
                    view.fileActions.openLink(target)
            }
        }
        // Lo que se abre aparte, en otra pestaña, y solo si lo pide la persona.
        onNewWindowRequested: request => {
            if (request.userInitiated)
                view.fileActions.openLink(request.requestedUrl)
        }
        onPermissionRequested: permission => permission.deny()
        onFileSystemAccessRequested: request => request.reject()
    }
    Component.onCompleted: {
        // Lo de su equipo o su red solo si lo pidió la persona (un enlace que
        // pulsó, lo que escribió), nunca porque lo pida el modelo.
        if (view.fileActions && view.fileActions.tabs.askedByPerson(location))
            WebGuard.trust(web.profile, location)
        web.url = location
    }
}
