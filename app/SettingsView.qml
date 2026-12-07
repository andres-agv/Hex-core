import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HexCore.Backend

// Los ajustes, a ventana completa: el menú de secciones va en la barra lateral
// (Sidebar.qml) y aquí se enseña la sección elegida, con su nombre arriba.
//
// Cada sección es una página en su fichero (`EnginePage`, `ModelsPage`…), una
// `SettingsPage` con grupos: un título y una tarjeta con filas, cada fila con
// su nombre y lo que hace a la izquierda y el control a la derecha
// (`SettingsGroup` y `SettingRow`). Las páginas reciben lo que usan como
// propiedades; lo que pasa entre dos páginas (abrir el catálogo en una
// pestaña) va por señales y lo une esta vista.
Item {
    id: view

    required property ChatSession chat
    required property AppSettings settings
    required property ModelLibrary models
    required property EngineManager engineManager
    required property AppUpdater updater
    // La memoria entre conversaciones; null si no se pudo abrir memory.db.
    property MemoryService memory: null
    // El nombre del modelo cargado, como lo enseña la cabecera del chat.
    property string loadedModelName: ""
    // Qué sección se enseña: su página (`page` en `sections` de Main.qml).
    property int section: 0
    // Pide enseñar otra sección (la cambia Main.qml).
    signal sectionRequested(int page)
    // Su nombre, para la cabecera.
    property string title: ""
    readonly property int fontSize: Theme.fontSize
    // Para las pruebas: el modelo abierto en el catálogo y si Motor y modelo
    // tiene cambios sin guardar.
    property alias openModel: modelsPage.openModel
    property alias engineUnsaved: enginePage.engineUnsaved

    // Al abrir los ajustes se vuelve a poner lo guardado en los borradores.
    onVisibleChanged: if (visible) { enginePage.load(); conversationPage.load(); lookAround() }
    onSectionChanged: lookAround()

    // Al abrir una página se mira lo que enseña: Modelos y Motor y modelo (donde
    // se eligen los bajados) miran la carpeta y, la primera vez, el catálogo, que
    // da sus nombres y su tipo; Motor y modelo y Actualizaciones, qué motor hay
    // instalado y, la primera vez, cuál hay publicado.
    function lookAround() {
        if (!visible)
            return
        if (section === 0 || section === 1) {
            models.refreshInstalled()
            if (models.catalogState === "idle" && settings.catalogUrl !== "")
                models.refreshCatalog()
        }
        if (section === 0 || section === 6) {
            engineManager.refreshInstalled()
            if (engineManager.manifestState === "idle" && settings.engineManifest !== "")
                engineManager.check()
        }
    }

    // ---- Cabecera ----
    Rectangle {
        id: header
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 52
        color: "transparent"
        Label {
            objectName: "settingsTitle"
            anchors.verticalCenter: parent.verticalCenter
            x: 24
            text: view.title
            font.pixelSize: view.fontSize + 3
            font.weight: Font.Medium
            color: Theme.text
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.hairline
        }
    }

    // Las páginas, en el orden de `page` en `sections` de Main.qml.
    StackLayout {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        currentIndex: view.section

        // 0
        EnginePage {
            id: enginePage
            chat: view.chat
            settings: view.settings
            models: view.models
            engineManager: view.engineManager
            loadedModelName: view.loadedModelName
            dialogParent: view
            onCatalogRequested: kind => {
                modelsPage.libraryKind = kind
                view.sectionRequested(1)
            }
        }
        // 1
        ModelsPage {
            id: modelsPage
            settings: view.settings
            models: view.models
            onChooseRequested: kind => {
                enginePage.installedKind = kind
                view.sectionRequested(0)
            }
        }
        // 2
        ConversationSettingsPage {
            id: conversationPage
            settings: view.settings
        }
        // 3
        WebPage {
            settings: view.settings
        }
        // 4
        InterfacePage {
            settings: view.settings
        }
        // 5
        DataPage {
            settings: view.settings
        }
        // 6
        UpdatesPage {
            chat: view.chat
            settings: view.settings
            engineManager: view.engineManager
            updater: view.updater
        }
        // 7 y 8: Herramientas y Acceso externo, aún sin página.
        Item {}
        Item {}
        // 9 y 10
        PersonalityPage {
            settings: view.settings
        }
        MemoryPage {
            settings: view.settings
            memory: view.memory
        }
    }
}
