#include "hexcore/hex_host.hpp"

#include "hexcore/gpu_info.hpp"
#include "hexcore/own_folders.hpp"
#include "hexcore/personality.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <optional>

namespace hexcore {

HexHost::HexHost(ChatSession& chat, Settings& settings, memory::MemoryService* memory, RemoteServer* remote,
                 QObject* parent)
    : QObject(parent), m_chat(chat), m_settings(settings), m_memory(memory), m_remote(remote) {
    // Lo que es de Hex, para que el agente no lo quite ni lo mueva: los datos,
    // los modelos, el motor, y los ficheros del motor y del modelo puestos aunque
    // estén fuera (solo esos ficheros, no la carpeta donde estén).
    const auto followOwn = [&settings] {
        QStringList folders{settings.dataFolder(), settings.modelsFolder(), settings.engineFolder()};
        for (const QString& file : {settings.runtimePath(), settings.modelPath()})
            if (!file.isEmpty() && QFileInfo(file).isFile())
                folders.append(QFileInfo(file).absoluteFilePath());
        setOwnFolders(folders);
    };
    followOwn();
    QObject::connect(&settings, &Settings::dataFolderChanged, this, followOwn);
    QObject::connect(&settings, &Settings::modelsChanged, this, followOwn);
    QObject::connect(&settings, &Settings::engineChanged, this, followOwn);
    wireModels();
    wireEngines();
    wireUpdater();
    wireWatchers();   // antes de wireChat, que pone las herramientas elegidas
    wireChat();
    wireRemote();
    wireSharing();
    wireStudio();
    if (m_remote)
        wirePhoneOptions(*m_remote, m_chat, m_settings, m_models, m_link);
}

// Con Hex se va su herramienta de los observadores, que sale del catálogo: eso
// no es que la persona la haya quitado, y no se guarda.
HexHost::~HexHost() {
    QObject::disconnect(&m_chat, nullptr, &m_settings, nullptr);
    m_chat.setAgentNote({});
}

void HexHost::followWeb(WebClient& web, Settings& settings) {
    const auto follow = [&web, &settings] {
        const QString engine = settings.activeSearchEngine();
        web.setSearchEngine(engine, settings.searchCredential(engine));
    };
    follow();
    QObject::connect(&settings, &hexcore::Settings::searchChanged, &web, follow);
    QObject::connect(&settings, &hexcore::Settings::searchTestRequested, &web, &hexcore::WebClient::trySearch);
    QObject::connect(&web, &hexcore::WebClient::tried, &settings, &hexcore::Settings::reportSearchTest);
}

// Un modelo de imagen o de video no se carga para conversar (la pantalla ya no lo deja,
// pero puede llegar por `--model` o por unos ajustes de antes).
bool HexHost::chatModelConverses() const {
    return m_models->converses(m_settings.activeModel());
}

bool HexHost::startChat(bool waitForUse) {
    if (!m_settings.activeConfigured())
        return false;
    if (!chatModelConverses()) {
        qWarning().noquote() << "motor: el modelo de chat es un modelo de imagen o de video y no se carga para conversar:"
                             << m_settings.activeModel();
        return false;
    }
    if (waitForUse)
        m_chat.prepare(m_settings.activeRuntime(), m_settings.activeModel(), m_settings.engineArguments());
    else
        m_chat.start(m_settings.activeRuntime(), m_settings.activeModel(), m_settings.engineArguments());
    return true;
}

void HexHost::wireModels() {
    Settings& settings = m_settings;
    m_models = new ModelLibrary(this);
    ModelLibrary* const models = m_models;
    // Los modelos: el catálogo, la carpeta y las descargas, siguiendo a los ajustes.
    const auto followModels = [models, &settings] {
        models->setFolder(settings.modelsFolder());
        models->setCatalogUrl(QUrl(settings.catalogUrl()));
    };
    followModels();
    QObject::connect(&settings, &hexcore::Settings::modelsChanged, models, followModels);
    // El catálogo da a los modelos de la carpeta su nombre y su tipo (uno de
    // imagen no se ofrece para conversar), así que se pide al arrancar y no
    // solo al abrir Ajustes; mientras llega, vale el último guardado.
    QTimer::singleShot(3000, models, [models, &settings] {
        if (models->catalogState() == QLatin1String("idle") && !settings.catalogUrl().isEmpty())
            models->refreshCatalog();
    });
    // La tarjeta, para recomendar variantes. `HEXCORE_VRAM_GB` la finge (pruebas, o
    // para ver qué se recomendaría en otro equipo); si no, se pregunta en otro
    // hilo, porque en Linux puede tardar lo que tarde `nvidia-smi`.
    if (qEnvironmentVariableIsSet("HEXCORE_VRAM_GB")) {
        const double gb = qEnvironmentVariable("HEXCORE_VRAM_GB").toDouble();
        models->setGpu(QStringLiteral("HEXCORE_VRAM_GB"), qint64(gb * 1024 * 1024 * 1024));
    } else {
        QPointer<hexcore::ModelLibrary> target(models);
        QThread* probe = QThread::create([target] {
            const hexcore::GpuInfo gpu = hexcore::detectGpu();
            QMetaObject::invokeMethod(QCoreApplication::instance(), [target, gpu] {
                if (target)
                    target->setGpu(gpu.name, gpu.vramBytes);
            });
        });
        QObject::connect(probe, &QThread::finished, probe, &QObject::deleteLater);
        probe->start();
    }
    // El primer modelo de texto que se baja pasa a ser el de chat si aún no hay
    // ninguno (la bienvenida baja uno mientras se sigue con los pasos, y la
    // descarga puede acabar con la bienvenida ya cerrada o en otra ejecución).
    QObject::connect(models, &hexcore::ModelLibrary::downloaded, &settings,
                     [models, &settings](const QString&, const QString& path) {
        if (settings.modelPath().isEmpty() && models->converses(path))
            settings.setEngine(settings.runtimePath(), path, settings.contextTokens());
    });
}

void HexHost::wireEngines() {
    Settings& settings = m_settings;
    // El motor: el instalado en la carpeta de datos y el publicado.
    m_engines = new EngineManager(this);
    EngineManager* const engines = m_engines;
    const auto followEngines = [engines, &settings] {
        engines->setFolder(settings.engineFolder());
        engines->setManifestUrl(QUrl(settings.engineManifest()));
    };
    followEngines();
    QObject::connect(&settings, &hexcore::Settings::dataFolderChanged, engines, followEngines);
    QObject::connect(&settings, &hexcore::Settings::engineSourceChanged, engines, followEngines);
    // Un motor recién instalado pasa a usarse si no había ninguno o si el de antes
    // también era uno instalado aquí; uno elegido a mano no se cambia solo.
    const auto useEngine = [&settings](const QString& runtime) {
        if (runtime.isEmpty())
            return;
        const QString managed = QDir::fromNativeSeparators(settings.engineFolder()) + QLatin1Char('/');
        const QString current = QDir::fromNativeSeparators(settings.runtimePath());
        if (current.compare(QDir::fromNativeSeparators(runtime), Qt::CaseInsensitive) == 0)
            return;
        if (current.isEmpty() || current.startsWith(managed, Qt::CaseInsensitive))
            settings.setEngine(runtime, settings.modelPath(), settings.contextTokens());
    };
    // Y los instalados que ya no sirven se quitan: todos menos el más nuevo y
    // el que está puesto. Al acabar de instalar uno se guarda también el que
    // había, que aún puede estar en marcha; ese se va al abrir Hex otra vez.
    QObject::connect(engines, &hexcore::EngineManager::installed, &settings,
                     [useEngine, engines, &settings](const QString&, const QString& runtime) {
        const QString before = settings.runtimePath();
        useEngine(runtime);
        engines->removeOldVersions({before, settings.runtimePath()});
    });
    // Y al abrir, el más nuevo de los instalados: si Hex se cerró mientras se
    // instalaba uno (al actualizarse Hex a la vez), seguía con el anterior.
    // Sin motor elegido también: uno instalado por la bienvenida en otra ejecución.
    if (settings.configured() || settings.runtimePath().isEmpty()) {
        engines->refreshInstalled();
        useEngine(engines->installedRuntime());
    }
    engines->removeOldVersions({settings.runtimePath()});
}

void HexHost::wireUpdater() {
    Settings& settings = m_settings;
    EngineManager* engines = m_engines;
    // Hex: si hay una versión más nueva publicada. Se mira una vez al abrir,
    // sin molestar; bajarla e instalarla lo pide la persona en Ajustes ›
    // Actualizaciones. HEXCORE_UPDATE_MANIFEST cambia de dónde se lee («off»: no se mira).
    m_updater = new AppUpdater(this);
    AppUpdater* const updater = m_updater;
    const auto followUpdates = [updater, &settings] {
        updater->setFolder(settings.dataFolder().isEmpty() ? QString()
                                                           : QDir(settings.dataFolder()).filePath(QStringLiteral("updates")));
    };
    followUpdates();
    QObject::connect(&settings, &hexcore::Settings::dataFolderChanged, updater, followUpdates);
    const QString manifest = qEnvironmentVariableIsSet("HEXCORE_UPDATE_MANIFEST")
                                 ? qEnvironmentVariable("HEXCORE_UPDATE_MANIFEST")
                                 : hexcore::defaultAppManifest();
    updater->setManifestUrl(manifest == QLatin1String("off") ? QUrl() : QUrl(manifest));
    QTimer::singleShot(4000, updater, [updater] { updater->check(); });
    // Y el motor: si hay uno instalado y se ha publicado otro, sale el mismo aviso.
    QTimer::singleShot(4500, engines, [engines] {
        engines->refreshInstalled();
        if (!engines->installedVersion().isEmpty() && engines->manifestState() == QLatin1String("idle"))
            engines->check();
    });
    // El instalador ya está en marcha: Hex se cierra para que pueda reemplazarlo.
    QObject::connect(updater, &hexcore::AppUpdater::quitRequested, QCoreApplication::instance(), &QCoreApplication::quit, Qt::QueuedConnection);
}

void HexHost::wireChat() {
    ChatSession& chat = m_chat;
    Settings& settings = m_settings;
    ModelLibrary* models = m_models;
    memory::MemoryService* memory = m_memory;
    chat.setTemperature(settings.temperature());
    QObject::connect(&settings, &hexcore::Settings::temperatureChanged, &chat,
                     [&chat, &settings] { chat.setTemperature(settings.temperature()); });
    chat.setUnloadAfter(settings.unloadMinutes());
    QObject::connect(&settings, &hexcore::Settings::unloadMinutesChanged, &chat,
                     [&chat, &settings] { chat.setUnloadAfter(settings.unloadMinutes()); });
    // El modelo de imagen se carga cuando el de texto pide una imagen.
    // Con el motor de otro equipo, el modelo de imagen es también suyo (por su nombre).
    chat.setImageModel(settings.activeImageModel());
    QObject::connect(&settings, &hexcore::Settings::imageModelChanged, &chat,
                     [&chat, &settings] { chat.setImageModel(settings.activeImageModel()); });
    // Con un modelo de chat que el catálogo marca `image_chat: false`, sin imágenes.
    const auto followImageChat = [&chat, models] { chat.setImageChat(models->imageChatOf(chat.modelPath())); };
    followImageChat();
    QObject::connect(&chat, &hexcore::ChatSession::modelChanged, models, followImageChat);
    QObject::connect(models, &hexcore::ModelLibrary::catalogChanged, &chat, followImageChat);
    // Lo que el modelo pide en el modo agente, del bloque `agent` del catálogo.
    // Encima, lo que la persona cambió en su equipo para ese modelo.
    const auto followAgentProfile = [&chat, models, &settings] {
        chat.setAgentProfile(models->agentProfileOf(chat.modelPath()), settings.agentOverride(chat.modelPath()));
    };
    followAgentProfile();
    QObject::connect(&chat, &hexcore::ChatSession::modelChanged, models, followAgentProfile);
    QObject::connect(models, &hexcore::ModelLibrary::catalogChanged, &chat, followAgentProfile);
    QObject::connect(&settings, &hexcore::Settings::agentOverridesChanged, &chat, followAgentProfile);
    // La tarjeta de este equipo. Con el motor de otro no se sabe cuánta tiene
    // aquel: sin ella, para una imagen se suelta siempre el modelo de texto.
    const auto followVram = [&chat, models, &settings] { chat.setVramGb(settings.remoteEngine() ? 0 : models->vramGb()); };
    followVram();
    QObject::connect(models, &hexcore::ModelLibrary::gpuChanged, &chat, followVram);
    QObject::connect(&settings, &hexcore::Settings::engineChanged, &chat, followVram);
    followExpertsOnCpu();
    chat.setThinkingLevel(settings.thinking());
    chat.setAcceptSafe(settings.acceptSafe());
    QObject::connect(&settings, &hexcore::Settings::acceptSafeChanged, &chat,
                     [&chat, &settings] { chat.setAcceptSafe(settings.acceptSafe()); });
    QObject::connect(&settings, &hexcore::Settings::thinkingChanged, &chat,
                     [&chat, &settings] { chat.setThinkingLevel(settings.thinking()); });
    QObject::connect(&settings, &hexcore::Settings::engineChanged, &chat, [this, &chat, &settings] {
        if (!chatModelConverses())
            return;
        if (settings.activeConfigured())
            chat.restart(settings.activeRuntime(), settings.activeModel(), settings.engineArguments());
        else if (settings.remoteEngine())
            chat.releaseEngine();
    });
    // La personalidad va al principio del prompt; vale desde la conversación siguiente.
    chat.setPersonality(hexcore::personalityBlock(settings.personality()));
    QObject::connect(&settings, &hexcore::Settings::personalityChanged, &chat, [&chat, &settings] {
        chat.setPersonality(hexcore::personalityBlock(settings.personality()));
    });
    if (memory) {
        memory->setEnabled(settings.memoryEnabled());
        QObject::connect(&settings, &hexcore::Settings::memoryEnabledChanged, memory,
                         [memory, &settings] { memory->setEnabled(settings.memoryEnabled()); });
    }
    // Las herramientas del agente que la persona tiene encendidas: se
    // recuperan al abrir y se guardan cada vez que cambia alguna.
    if (settings.agentToolsChosen())
        chat.setAgentTools(settings.agentTools());
    QObject::connect(&chat, &hexcore::ChatSession::agentToolsChanged, &settings,
                     [&chat, &settings] { settings.setAgentTools(chat.agentTools()); });
}

// Calcular en la CPU los expertos que no caben en la gráfica (experimental). El
// motor lo lee de HELIOS_EXPERTOS_CPU al cargar el modelo, y los motores que
// lanza Hex (también el que presta) heredan su entorno: encendido, `auto`;
// apagado, lo que hubiera al abrir Hex (de normal, nada). Como el motor lo
// decide al cargar, cambiarlo recarga el modelo si está cargado; en reposo,
// lo toma la carga siguiente.
void HexHost::followExpertsOnCpu() {
    static const char kVariable[] = "HELIOS_EXPERTOS_CPU";
    const std::optional<QByteArray> outer =
        qEnvironmentVariableIsSet(kVariable) ? std::optional(qgetenv(kVariable)) : std::nullopt;
    const auto current = [] {
        return qEnvironmentVariableIsSet(kVariable) ? std::optional(qgetenv(kVariable)) : std::nullopt;
    };
    const auto apply = [this, outer, current](bool reload) {
        const std::optional<QByteArray> before = current();
        if (m_settings.expertsOnCpu())
            qputenv(kVariable, "auto");
        else if (outer)
            qputenv(kVariable, *outer);
        else
            qunsetenv(kVariable);
        if (!reload || current() == before)
            return;
        if (!m_settings.remoteEngine() && m_chat.runtime().running() && m_settings.activeConfigured() &&
            chatModelConverses())
            m_chat.restart(m_settings.activeRuntime(), m_settings.activeModel(), m_settings.engineArguments());
    };
    apply(false);
    QObject::connect(&m_settings, &Settings::expertsOnCpuChanged, this, [apply] { apply(true); });
}

void HexHost::wireRemote() {
    Settings& settings = m_settings;
    RemoteServer* remote = m_remote;
    if (remote) {
        const auto followRemote = [remote, &settings] {
            remote->setWebAllowed(settings.webAllowed());
            remote->setLanguage(settings.language());
            remote->setLanEnabled(settings.lanAccess());
            remote->setTailscaleEnabled(settings.tailscaleAccess());
        };
        followRemote();
        QObject::connect(&settings, &hexcore::Settings::lanAccessChanged, remote, followRemote);
        QObject::connect(&settings, &hexcore::Settings::tailscaleAccessChanged, remote, followRemote);
        QObject::connect(&settings, &hexcore::Settings::webAllowedChanged, remote, followRemote);
        QObject::connect(&settings, &hexcore::Settings::languageChanged, remote, followRemote);
    }
}

}
