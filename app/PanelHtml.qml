import QtQuick
import QtWebEngine
import HexCore.Backend

// Una página HTML en el panel lateral, con WebEngine. Corre encerrada (ver
// `WebGuard`): no cambia de página, sus enlaces se abren en el navegador de la
// persona y no guarda nada de una vez para otra. Este fichero solo se carga
// cuando hay una página que enseñar: importa el navegador entero.
Item {
    id: view
    // La ruta del fichero y si puede pedir piezas a Internet.
    property string path: ""
    property bool network: false
    readonly property url home: Helpers.localFile(path)
    function reload() {
        web.reload()
    }
    onNetworkChanged: WebGuard.protect(profile, network)

    WebEngineProfile {
        id: profile
        offTheRecord: true
        Component.onCompleted: WebGuard.protect(profile, view.network)
    }
    WebEngineView {
        id: web
        objectName: "panelWeb"
        anchors.fill: parent
        profile: profile
        url: view.home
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
            // Ella misma (y sus anclas) sí; lo demás, fuera.
            if (target.split("#")[0] === view.home.toString().split("#")[0])
                return
            request.reject()
            if (/^https?:/i.test(target))
                Qt.openUrlExternally(request.url)
        }
        onNewWindowRequested: request => {
            if (/^https?:/i.test(request.requestedUrl.toString()))
                Qt.openUrlExternally(request.requestedUrl)
        }
        onContextMenuRequested: request => request.accepted = true
    }
}
