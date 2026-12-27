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
    property RemoteServer remote: null
    property EngineServer lender: null
    property EngineLink engineLink: null
    property var nameOf: file => file
    // El nombre del modelo cargado, como lo enseña la cabecera del chat.
    property string loadedModelName: ""
    // Y el de imagen elegido.
    property string imageModelName: ""
    // Qué sección se enseña: su página (`page` en `sections` de Main.qml).
    property int section: 0
    // Pide enseñar otra sección (la cambia Main.qml).
    signal sectionRequested(int page)
    signal welcomeRequested()
    // Su nombre y lo que se ajusta en ella, para la cabecera.
    property string title: ""
    property string about: ""
    readonly property int fontSize: Theme.fontSize
    // Para las pruebas: el modelo abierto en el catálogo y si Motor y modelo
    // tiene cambios sin guardar.
    property string openModel: ""
    onOpenModelChanged: if (modelsSlot.item) modelsSlot.item.openModel = openModel
    readonly property bool engineUnsaved: engineSlot.item ? engineSlot.item.engineUnsaved : false

    // Al abrir los ajustes se vuelve a poner lo guardado en los borradores.
    onVisibleChanged: if (visible) {
        if (engineSlot.item) engineSlot.item.load()
        if (conversationSlot.item) conversationSlot.item.load()
        lookAround()
    }
    onSectionChanged: lookAround()

    // El catálogo, en la pestaña de ese tipo («text», «image» o «video»).
    function openCatalog(kind) {
        modelsSlot.active = true
        modelsSlot.item.libraryKind = kind
        sectionRequested(1)
    }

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
    // El nombre de la sección en grande y, debajo, qué se ajusta en ella,
    // alineados con la columna de las tarjetas (`SettingsPage`).
    Item {
        id: header
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: headerColumn.implicitHeight + 44
        ColumnLayout {
            id: headerColumn
            y: 36
            width: Math.min(Theme.settingsWidth, view.width - 64)
            x: Math.round((view.width - width) / 2)
            spacing: 6
            Label {
                objectName: "settingsTitle"
                text: view.title
                font.pixelSize: 26
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Label {
                objectName: "settingsAbout"
                visible: view.about !== ""
                Layout.fillWidth: true
                Layout.maximumWidth: 640
                text: view.about
                wrapMode: Text.Wrap
                lineHeight: 1.15
                font.pixelSize: Theme.fontSize
                color: Theme.textMuted
            }
        }
    }

    // Las páginas, en el orden de `page` en `sections` de Main.qml. Cada una se
    // crea la primera vez que se entra en ella y ya se queda: con las diez
    // hechas al arrancar, la ventana tardaba en salir por ajustes que quizá no
    // se abran.
    component Slot: Loader {
        required property int page
        readonly property bool wanted: view.visible && view.section === page
        active: false
        onWantedChanged: if (wanted) active = true
        Component.onCompleted: if (wanted) active = true
    }
    StackLayout {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        currentIndex: view.section

        Slot {
            id: engineSlot
            page: 0
            onLoaded: item.load()
            sourceComponent: EnginePage {
                chat: view.chat
                settings: view.settings
                models: view.models
                engineManager: view.engineManager
                engineLink: view.engineLink
                nameOf: view.nameOf
                loadedModelName: view.loadedModelName
                imageModelName: view.imageModelName
                dialogParent: view
                onCatalogRequested: kind => view.openCatalog(kind)
            }
        }
        Slot {
            id: modelsSlot
            page: 1
            onLoaded: if (view.openModel !== "") item.openModel = view.openModel
            sourceComponent: ModelsPage {
                settings: view.settings
                engineManager: view.engineManager
                models: view.models
                onOpenModelChanged: view.openModel = openModel
                onChooseRequested: kind => {
                    engineSlot.active = true
                    engineSlot.item.installedKind = kind
                    view.sectionRequested(0)
                }
            }
        }
        Slot {
            id: conversationSlot
            page: 2
            onLoaded: item.load()
            sourceComponent: ConversationSettingsPage {
                settings: view.settings
                chat: view.chat
            }
        }
        Slot {
            page: 3
            sourceComponent: WebPage { settings: view.settings }
        }
        Slot {
            page: 4
            sourceComponent: InterfacePage { settings: view.settings }
        }
        Slot {
            page: 5
            sourceComponent: DataPage { settings: view.settings }
        }
        Slot {
            page: 6
            sourceComponent: UpdatesPage {
                chat: view.chat
                settings: view.settings
                engineManager: view.engineManager
                updater: view.updater
                onWelcomeRequested: view.welcomeRequested()
            }
        }
        // 7: Herramientas, aún sin página.
        Item {}
        Slot {
            page: 8
            sourceComponent: RemotePage {
                settings: view.settings
                remote: view.remote
                lender: view.lender
            }
        }
        Slot {
            page: 9
            sourceComponent: PersonalityPage { settings: view.settings }
        }
        Slot {
            page: 10
            sourceComponent: MemoryPage {
                settings: view.settings
                memory: view.memory
            }
        }
    }
}
