#include "backend.hpp"
#include "engine_sharing.hpp"
#include "phone_options.hpp"

#include "markdown.hpp"
#include "title_bar.hpp"

#include "hexcore/app_updater.hpp"
#include "hexcore/engine_manager.hpp"
#include "hexcore/gpu_info.hpp"
#include "hexcore/model_library.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QNetworkRequest>
#include <QQmlNetworkAccessManagerFactory>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTranslator>
#include <QtQml>

namespace hexui {

namespace {

// Las pantallas no salen a la red. El texto del modelo se pinta como Markdown, y
// una imagen enlazada en él haría una petición a donde el modelo dijera.
class NoNetwork : public QNetworkAccessManager {
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply* createRequest(Operation operation, const QNetworkRequest&, QIODevice* data) override {
        // Una petición sin dirección falla en el acto, sin tocar la red.
        return QNetworkAccessManager::createRequest(operation, QNetworkRequest(), data);
    }
};

class NoNetworkFactory : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager* create(QObject* parent) override { return new NoNetwork(parent); }
};

// Un estilo fijo, el mismo en Windows y en Linux, que sigue entero el tema
// claro u oscuro del sistema. El que Qt elige por defecto en Windows mezclaba
// fondo oscuro con texto negro. Solo se puede elegir antes de cargar QML.
void applyStyle() {
    static bool styled = false;
    if (styled)
        return;
    QQuickStyle::setStyle(QStringLiteral("Fusion"));
    // El texto con el rasterizado del sistema (ClearType/FreeType, con su
    // ajuste a los píxeles), no con el de Qt Quick por campos de distancia:
    // ese sale fino y desvaído, sobre todo letra oscura en el tema claro.
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    styled = true;
}

// Un modelo de imagen no se carga para conversar (la pantalla ya no lo deja,
// pero puede llegar por `--model` o por unos ajustes de antes).
bool chatModelIsImage(const hexcore::ModelLibrary* models, const hexcore::Settings& settings) {
    return models && models->kindOf(settings.activeModel()) == QLatin1String("image");
}

}

std::unique_ptr<QLockFile> lockDataFolder(const QDir& data, bool* heldByAnother) {
    auto lock = std::make_unique<QLockFile>(data.filePath(QStringLiteral("hex-core.lock")));
    // Sin caducidad: un Hex abierto varios días sigue siendo el dueño. El de
    // uno que murió sin soltarlo se reconoce porque ese proceso ya no existe.
    lock->setStaleLockTime(0);
    const bool locked = lock->tryLock(0);
    if (heldByAnother)
        *heldByAnother = !locked && lock->error() == QLockFile::LockFailedError;
    if (!locked)
        lock.reset();
    return lock;
}

void loadAlreadyOpen(QQmlApplicationEngine& engine, const QString& folder) {
    applyStyle();
    static NoNetworkFactory offline;
    engine.setNetworkAccessManagerFactory(&offline);
    engine.setInitialProperties({{QStringLiteral("folder"), folder}});
    engine.loadFromModule("HexCore", "AlreadyOpen");
}

bool startChat(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, hexcore::Settings& settings) {
    if (!settings.activeConfigured())
        return false;
    if (chatModelIsImage(engine.findChild<hexcore::ModelLibrary*>(QString(), Qt::FindDirectChildrenOnly), settings)) {
        qWarning().noquote() << "motor: el modelo de chat es un modelo de imagen y no se carga para conversar:"
                             << settings.activeModel();
        return false;
    }
    chat.start(settings.activeRuntime(), settings.activeModel(), settings.engineArguments());
    return true;
}

bool installTranslation(const QLocale& locale) {
    static QTranslator* current = nullptr;
    if (current) {
        QCoreApplication::removeTranslator(current);
        delete current;
        current = nullptr;
    }
    auto* translator = new QTranslator(QCoreApplication::instance());
    if (!translator->load(locale, QStringLiteral("hexcore"), QStringLiteral("_"), QStringLiteral(":/i18n"))) {
        delete translator;
        return false;
    }
    QCoreApplication::installTranslator(translator);
    current = translator;
    return true;
}

void connectWebSettings(hexcore::WebClient& web, hexcore::Settings& settings) {
    const auto follow = [&web, &settings] {
        const QString engine = settings.activeSearchEngine();
        web.setSearchEngine(engine, settings.searchCredential(engine));
    };
    follow();
    QObject::connect(&settings, &hexcore::Settings::searchChanged, &web, follow);
    QObject::connect(&settings, &hexcore::Settings::searchTestRequested, &web, &hexcore::WebClient::trySearch);
    QObject::connect(&web, &hexcore::WebClient::tried, &settings, &hexcore::Settings::reportSearchTest);
}

void loadMainWindow(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, hexcore::Settings& settings,
                    const QString& storageError, hexcore::memory::MemoryService* memory,
                    hexcore::RemoteServer* remote) {
    applyStyle();
    qmlRegisterUncreatableType<hexcore::ChatSession>("HexCore.Backend", 1, 0, "ChatSession",
                                                     QStringLiteral("la crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::Settings>("HexCore.Backend", 1, 0, "AppSettings",
                                                  QStringLiteral("los crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::ModelLibrary>("HexCore.Backend", 1, 0, "ModelLibrary",
                                                      QStringLiteral("la crea la aplicación"));
    // Los modelos: el catálogo, la carpeta y las descargas, siguiendo a los ajustes.
    auto* models = new hexcore::ModelLibrary(&engine);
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
            QMetaObject::invokeMethod(qApp, [target, gpu] {
                if (target)
                    target->setGpu(gpu.name, gpu.vramBytes);
            });
        });
        QObject::connect(probe, &QThread::finished, probe, &QObject::deleteLater);
        probe->start();
    }
    // El motor: el instalado en la carpeta de datos y el publicado.
    qmlRegisterUncreatableType<hexcore::EngineManager>("HexCore.Backend", 1, 0, "EngineManager",
                                                       QStringLiteral("lo crea la aplicación"));
    auto* engines = new hexcore::EngineManager(&engine);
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
    // El primer modelo de texto que se baja pasa a ser el de chat si aún no hay
    // ninguno (la bienvenida baja uno mientras se sigue con los pasos, y la
    // descarga puede acabar con la bienvenida ya cerrada o en otra ejecución).
    QObject::connect(models, &hexcore::ModelLibrary::downloaded, &settings,
                     [models, &settings](const QString&, const QString& path) {
        if (settings.modelPath().isEmpty() && models->kindOf(path) != QLatin1String("image"))
            settings.setEngine(settings.runtimePath(), path, settings.contextTokens());
    });
    // Y al abrir, el más nuevo de los instalados: si Hex se cerró mientras se
    // instalaba uno (al actualizarse Hex a la vez), seguía con el anterior.
    // Sin motor elegido también: uno instalado por la bienvenida en otra ejecución.
    if (settings.configured() || settings.runtimePath().isEmpty()) {
        engines->refreshInstalled();
        useEngine(engines->installedRuntime());
    }
    engines->removeOldVersions({settings.runtimePath()});
    // Hex: si hay una versión más nueva publicada. Se mira una vez al abrir,
    // sin molestar; bajarla e instalarla lo pide la persona en Ajustes ›
    // Actualizaciones. HEXCORE_UPDATE_MANIFEST cambia de dónde se lee («off»: no se mira).
    qmlRegisterUncreatableType<hexcore::AppUpdater>("HexCore.Backend", 1, 0, "AppUpdater",
                                                    QStringLiteral("lo crea la aplicación"));
    auto* updater = new hexcore::AppUpdater(&engine);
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
    QObject::connect(updater, &hexcore::AppUpdater::quitRequested, qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    static Markdown markdown;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "Markdown", &markdown);
    static TitleBar titleBar;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "TitleBar", &titleBar);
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
    chat.setThinkingLevel(settings.thinking());
    QObject::connect(&settings, &hexcore::Settings::thinkingChanged, &chat,
                     [&chat, &settings] { chat.setThinkingLevel(settings.thinking()); });
    QObject::connect(&settings, &hexcore::Settings::engineChanged, &chat, [&chat, &settings, models] {
        if (chatModelIsImage(models, settings))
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
    qmlRegisterUncreatableType<hexcore::memory::MemoryService>("HexCore.Backend", 1, 0, "MemoryService",
                                                              QStringLiteral("la crea la aplicación"));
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
    qmlRegisterUncreatableType<hexcore::RemoteServer>("HexCore.Backend", 1, 0, "RemoteServer",
                                                      QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::RemoteAccount>("HexCore.Backend", 1, 0, "RemoteAccount",
                                                       QStringLiteral("lo crea la aplicación"));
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
    QObject::connect(&settings, &hexcore::Settings::languageChanged, &engine, [&engine, &settings] {
        installTranslation(settings.language().isEmpty() ? QLocale() : QLocale(settings.language()));
        engine.retranslate();
    });
    const EngineSharing sharing = wireEngineSharing(engine, chat, settings, models, remote ? remote->account() : nullptr);
    if (remote)
        wirePhoneOptions(*remote, chat, settings, models, sharing.link);
    static NoNetworkFactory offline;
    engine.setNetworkAccessManagerFactory(&offline);
    engine.setInitialProperties({{QStringLiteral("chat"), QVariant::fromValue(&chat)},
                                 {QStringLiteral("settings"), QVariant::fromValue(&settings)},
                                 {QStringLiteral("models"), QVariant::fromValue(models)},
                                 {QStringLiteral("engines"), QVariant::fromValue(engines)},
                                 {QStringLiteral("updater"), QVariant::fromValue(updater)},
                                 {QStringLiteral("memory"), QVariant::fromValue(memory)},
                                 {QStringLiteral("remote"), QVariant::fromValue(remote)},
                                 {QStringLiteral("lender"), QVariant::fromValue(sharing.lender)},
                                 {QStringLiteral("engineLink"), QVariant::fromValue(sharing.link)},
                                 {QStringLiteral("storageError"), storageError}});
    engine.loadFromModule("HexCore", "Main");
}

}
