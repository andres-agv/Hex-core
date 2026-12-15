import QtQuick
import QtWebEngine
import HexCore.Backend

// Una página HTML del equipo en el panel lateral, con WebEngine. Corre
// encerrada (ver `WebGuard`): no cambia de página, sus enlaces se abren aparte
// y no guarda nada de una vez para otra. Este fichero solo se carga cuando hay
// una que enseñar: importa el navegador entero.
PanelView {
    id: view
    readonly property string home: Helpers.localFile(location)
    function reload() {
        web.reload()
    }
    onNetworkChanged: WebGuard.setNetwork(web.profile, network)

    WebEngineView {
        id: web
        objectName: "panelWeb"
        // El enlace que hay bajo el ratón o con el foco del teclado.
        property string pointed: ""
        onLinkHovered: link => pointed = link.toString()
        anchors.fill: parent
        backgroundColor: "white"
        settings.localContentCanAccessRemoteUrls: false
        settings.localContentCanAccessFileUrls: false
        settings.javascriptCanOpenWindows: false
        settings.javascriptCanAccessClipboard: false
        settings.pluginsEnabled: false
        settings.pdfViewerEnabled: false
        onNavigationRequested: request => {
            if (!request.isMainFrame)
                return
            const target = request.url.toString()
            // Ella misma (y sus anclas) sí; lo demás, aparte, y solo si es el
            // enlace que la persona señala: para Qt, lo que hace un script por
            // su cuenta también es «pulsar un enlace».
            if (target.split("#")[0] === Qt.url(view.home).toString())
                return
            request.reject()
            if (target === pointed)
                view.fileActions.openLink(target)
        }
        onNewWindowRequested: request => {
            if (request.userInitiated)
                view.fileActions.openLink(request.requestedUrl)
        }
        onPermissionRequested: permission => permission.deny()
        onContextMenuRequested: request => request.accepted = true
    }
    // Primero las reglas y después la página. (Sin atar el perfil a `network`:
    // al cambiarla se haría otro.)
    Component.onCompleted: {
        web.profile = WebGuard.fileProfile(view, network)
        web.url = home
    }
}
