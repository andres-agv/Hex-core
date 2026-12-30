#include "backend.hpp"

#include "background.hpp"

#include "links.hpp"
#include "markdown.hpp"
#include "panel_tabs.hpp"
#include "system_start.hpp"
#include "title_bar.hpp"
#include "video_thumbs.hpp"
#include "web_guard.hpp"

#include "hexcore/app_updater.hpp"
#include "hexcore/engine_manager.hpp"
#include "hexcore/file_preview.hpp"
#include "hexcore/hex_host.hpp"
#include "hexcore/model_library.hpp"

#include <QCoreApplication>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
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
    // El texto con el rasterizado del sistema (ClearType/FreeType), no con el
    // de Qt Quick por campos de distancia: ese sale fino y desvaído, sobre todo
    // letra oscura en el tema claro. Tampoco por curvas
    // (`CurveTextRendering`): con conversaciones largas la ventana iba a tirones.
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    // La letra va dentro de Hex (Lato, `third_party/lato`): la misma en Windows
    // y en Linux, y más llena que la del sistema, que a 15 px sobre fondo
    // oscuro costaba leer. La ventana la toma de aquí (`Main.qml`). Si no se
    // pudiera cargar, se queda la del sistema.
    QString family;
    for (const char* style : {"Regular", "Italic", "Bold", "BoldItalic"}) {
        const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/Lato-%1.ttf").arg(QLatin1String(style)));
        if (family.isEmpty() && id >= 0)
            family = QFontDatabase::applicationFontFamilies(id).value(0);
    }
    if (!family.isEmpty()) {
        QFont font = QGuiApplication::font();
        font.setFamily(family);
        // Sin ajustar los trazos a los píxeles: el de Lato se come trazos
        // finos en algunas líneas (la barra de la «e») y engorda otros.
        font.setHintingPreference(QFont::PreferNoHinting);
        QGuiApplication::setFont(font);
    }
    styled = true;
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

bool startChat(QQmlApplicationEngine& engine, hexcore::ChatSession&, hexcore::Settings&, bool waitForUse) {
    auto* host = engine.findChild<hexcore::HexHost*>(QString(), Qt::FindDirectChildrenOnly);
    return host && host->startChat(waitForUse);
}

void connectNotices(QQmlApplicationEngine& engine, Background& background) {
    auto* host = engine.findChild<hexcore::HexHost*>(QString(), Qt::FindDirectChildrenOnly);
    if (!host)
        return;
    QObject::connect(host->notices(), &hexcore::Notices::noticed, &background, &Background::notify);
    QObject::connect(&background, &Background::used, host->waker(), &hexcore::WatcherWaker::personHere);
    const QPointer<QObject> window(engine.rootObjects().value(0));
    host->waker()->setDrafting([window] { return window && window->property("drafting").toBool(); });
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
    hexcore::HexHost::followWeb(web, settings);
}

void loadMainWindow(QQmlApplicationEngine& engine, hexcore::ChatSession& chat, hexcore::Settings& settings,
                    const QString& storageError, hexcore::memory::MemoryService* memory,
                    hexcore::RemoteServer* remote, bool hidden) {
    applyStyle();
    qmlRegisterUncreatableType<hexcore::ChatSession>("HexCore.Backend", 1, 0, "ChatSession",
                                                     QStringLiteral("la crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::Desk>("HexCore.Backend", 1, 0, "Desk",
                                              QStringLiteral("la lleva la conversación"));
    qmlRegisterUncreatableType<hexcore::Settings>("HexCore.Backend", 1, 0, "AppSettings",
                                                  QStringLiteral("los crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::ModelLibrary>("HexCore.Backend", 1, 0, "ModelLibrary",
                                                      QStringLiteral("la crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::EngineManager>("HexCore.Backend", 1, 0, "EngineManager",
                                                       QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::AppUpdater>("HexCore.Backend", 1, 0, "AppUpdater",
                                                    QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::memory::MemoryService>("HexCore.Backend", 1, 0, "MemoryService",
                                                              QStringLiteral("la crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::RemoteServer>("HexCore.Backend", 1, 0, "RemoteServer",
                                                      QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::RemoteAccount>("HexCore.Backend", 1, 0, "RemoteAccount",
                                                       QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::EngineServer>("HexCore.Backend", 1, 0, "EngineServer",
                                                      QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::EngineLink>("HexCore.Backend", 1, 0, "EngineLink",
                                                    QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::studio::Studio>("HexCore.Backend", 1, 0, "Studio",
                                                        QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::Watchers>("HexCore.Backend", 1, 0, "Watchers",
                                                  QStringLiteral("los crea la aplicación"));
    static VideoThumbs videoThumbs;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "VideoThumbs", &videoThumbs);
    static Markdown markdown;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "Markdown", &markdown);
    static TitleBar titleBar;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "TitleBar", &titleBar);
    // Para Ajustes: si este Hex se puede abrir al iniciar sesión. Quien lo
    // apunta de verdad es el de `main.cpp`, que sigue a los ajustes.
    static SystemStart systemStart(SystemStart::installedProgram(), SystemStart::defaultPlace());
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "SystemStart", &systemStart);
    // El panel lateral: lo abierto, qué clase de fichero es cada cosa, dónde va
    // un enlace y lo que puede pedir una página.
    qmlRegisterType<PanelTabs>("HexCore.Backend", 1, 0, "PanelTabs");
    static Links links;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "Links", &links);
    static hexcore::FilePreview filePreview;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "FilePreview", &filePreview);
    static WebGuard webGuard;
    qmlRegisterSingletonInstance("HexCore.Backend", 1, 0, "WebGuard", &webGuard);
    // Las piezas de la aplicación y sus reglas son del núcleo (`HexHost`): aquí
    // solo se crean, viven lo que el motor de QML y se le enseñan a la ventana.
    auto* host = new hexcore::HexHost(chat, settings, memory, remote, &engine);
    QObject::connect(&settings, &hexcore::Settings::languageChanged, &engine, [&engine, &settings] {
        installTranslation(settings.language().isEmpty() ? QLocale() : QLocale(settings.language()));
        engine.retranslate();
    });
    static NoNetworkFactory offline;
    engine.setNetworkAccessManagerFactory(&offline);
    engine.setInitialProperties({{QStringLiteral("chat"), QVariant::fromValue(&chat)},
                                 {QStringLiteral("settings"), QVariant::fromValue(&settings)},
                                 {QStringLiteral("models"), QVariant::fromValue(host->models())},
                                 {QStringLiteral("engines"), QVariant::fromValue(host->engines())},
                                 {QStringLiteral("updater"), QVariant::fromValue(host->updater())},
                                 {QStringLiteral("memory"), QVariant::fromValue(memory)},
                                 {QStringLiteral("remote"), QVariant::fromValue(remote)},
                                 {QStringLiteral("lender"), QVariant::fromValue(host->lender())},
                                 {QStringLiteral("engineLink"), QVariant::fromValue(host->link())},
                                 {QStringLiteral("studioService"), QVariant::fromValue(host->studio())},
                                 {QStringLiteral("watchers"), QVariant::fromValue(host->watchers())},
                                 {QStringLiteral("storageError"), storageError},
                                 {QStringLiteral("visible"), !hidden}});
    engine.loadFromModule("HexCore", "Main");
}

}
