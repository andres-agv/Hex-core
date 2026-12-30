#include <QCommandLineParser>
#include <QDir>
#include <QApplication>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QStandardPaths>
#include <QtWebEngineQuick>

#include "app_log.hpp"
#include "background.hpp"
#include "backend.hpp"
#include "desktop_entry.hpp"
#include "system_start.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_service.hpp"
#include "hexcore/memory/memory_store.hpp"
#include "hexcore/memory_wiring.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "hexcore/settings.hpp"
#include "hexcore/stop_signals.hpp"
#include "hexcore/version.hpp"

int main(int argc, char* argv[]) {
    // El panel lateral enseña HTML con WebEngine: hay que decirlo antes de
    // crear la aplicación (comparte el contexto de OpenGL con la ventana).
    QtWebEngineQuick::initialize();
    // QApplication y no QGuiApplication: el icono junto al reloj es de Qt Widgets.
    QApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("Hex-core"));
    QGuiApplication::setApplicationVersion(hexcore::version());
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/qt/qml/HexCore/assets/hex.png")));
    // En Linux la barra de tareas busca el icono en el .desktop con este nombre.
    QGuiApplication::setDesktopFileName(QString::fromLatin1(hexui::kDesktopId));
#if defined(Q_OS_LINUX)
    // Un AppImage suelto no está en el menú ni tiene icono en la barra: se
    // registra en el escritorio del usuario (y se corrige si se movió).
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    QString desktopError;
    if (!appImage.isEmpty()
        && !hexui::installDesktopEntry(appImage, QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation),
                                       &desktopError))
        qWarning("No se pudo registrar Hex en el escritorio: %s", qPrintable(desktopError));
#endif

    // El motor y el modelo se eligen en la pantalla de ajustes y quedan guardados.
    // Lo que se dé aquí vale para esta ejecución y pasa por delante.
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions({
        {QStringLiteral("runtime"), QStringLiteral("Path to helios_runtime, for this run."), QStringLiteral("file"),
         qEnvironmentVariable("HEXCORE_RUNTIME")},
        {QStringLiteral("model"), QStringLiteral("Path to the HNF model, for this run."), QStringLiteral("file"),
         qEnvironmentVariable("HEXCORE_MODEL")},
        {QStringLiteral("ctx"), QStringLiteral("Context size in tokens, or auto to let the engine choose, for this run."),
         QStringLiteral("tokens")},
        {QStringLiteral("lang"), QStringLiteral("Interface language for this run: en or es."), QStringLiteral("code")},
        {QStringLiteral("data"), QStringLiteral("Folder where conversations and settings are kept."),
         QStringLiteral("folder"), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)},
        {QStringLiteral("background"),
         QStringLiteral("Start without showing the window, as when the computer starts.")},
        {QStringLiteral("reset-account"),
         QStringLiteral("Delete the account used from the phone and other computers; the first one to arrive from home creates a new one.")},
    });
    parser.process(app);

    // Las conversaciones y los ajustes, en la carpeta de datos del usuario. Si
    // no se puede abrir el fichero de conversaciones se conversa igual, sin
    // guardar, y la ventana lo dice.
    hexcore::ConversationStore store;
    // La memoria, en su propio fichero: nunca toca conversations.db.
    hexcore::memory::MemoryStore memoryStore;
    hexcore::Settings settings;
    QString storageError;
    const QDir data(parser.value(QStringLiteral("data")));
    const bool hasData = data.mkpath(QStringLiteral("."));
    // Un solo Hex por carpeta de datos: el segundo lo dice y no toca nada de ella.
    bool heldByAnother = false;
    const std::unique_ptr<QLockFile> dataLock = hasData ? hexui::lockDataFolder(data, &heldByAnother) : nullptr;
    if (heldByAnother) {
        // El que ya está abierto (quizá escondido) enseña su ventana.
        if (hexui::Background::askToShow(hexui::Background::serverName(data)))
            return 0;
        // El idioma, mirando los ajustes sin abrirlos (abrirlos los reescribe).
        const QString chosen = parser.isSet(QStringLiteral("lang"))
            ? parser.value(QStringLiteral("lang"))
            : QSettings(data.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat)
                  .value(QStringLiteral("interface/language")).toString();
        hexui::installTranslation(chosen.isEmpty() ? QLocale() : QLocale(chosen));
        QQmlApplicationEngine notice;
        hexui::loadAlreadyOpen(notice, QDir::toNativeSeparators(data.absolutePath()));
        return notice.rootObjects().isEmpty() ? 1 : app.exec();
    }
    if (!hasData) {
        storageError = QDir::toNativeSeparators(data.absolutePath());
    } else {
        hexui::startLog(data.filePath(QStringLiteral("hex-core.log")));
        hexui::watchInterface();
        store.open(data.filePath(QStringLiteral("conversations.db")), &storageError);
        QString memoryError;
        if (!memoryStore.open(data.filePath(QStringLiteral("memory.db")), &memoryError))
            qWarning().noquote() << "memoria: no se pudo abrir memory.db:" << memoryError;
        settings.open(data.filePath(QStringLiteral("settings.ini")));
    }
    const QString runtime = parser.value(QStringLiteral("runtime"));
    const QString model = parser.value(QStringLiteral("model"));
    if (!runtime.isEmpty() || !model.isEmpty() || parser.isSet(QStringLiteral("ctx"))) {
        settings.overrideEngine(runtime.isEmpty() ? settings.runtimePath() : runtime,
                                model.isEmpty() ? settings.modelPath() : model,
                                parser.isSet(QStringLiteral("ctx")) ? parser.value(QStringLiteral("ctx")).toInt()
                                                                    : settings.contextTokens());
    }

    const QString language = parser.isSet(QStringLiteral("lang")) ? parser.value(QStringLiteral("lang"))
                                                                  : settings.language();
    hexui::installTranslation(language.isEmpty() ? QLocale() : QLocale(language));

    // La web: solo se usa en los mensajes en que la persona la pide.
    hexcore::WebClient web;
    hexui::connectWebSettings(web, settings);

    hexcore::ChatSession chat;
    chat.setStore(&store);
    chat.setWeb(&web);
    // Sin memory.db no hay memoria: la sesión queda como siempre.
    hexcore::memory::MemoryService memory(&memoryStore);
    if (memoryStore.isOpen())
        hexcore::attachMemory(chat, memory, &store);
    QObject::connect(&memory, &hexcore::memory::MemoryService::remembered, &app,
                     [](const QString&) { qInfo().noquote() << "memoria: recuerdo guardado"; });
    // Al registro: lo que dice el motor, cómo cambia la conversación y lo que
    // se va añadiendo (sin el texto).
    QObject::connect(&chat.runtime(), &hexcore::RuntimeClient::diagnostic, &app,
                     [](const QString& line) { qInfo().noquote() << "motor:" << line; });
    QObject::connect(&chat, &hexcore::ChatSession::stateChanged, &app, [&chat] {
        qInfo().noquote() << "estado:" << QVariant::fromValue(chat.state()).toString() << chat.error();
    });
    QObject::connect(chat.messages(), &QAbstractItemModel::rowsInserted, &app,
                     [&chat](const QModelIndex&, int first) {
        qInfo().noquote() << "mensaje" << first << chat.messages()->index(first).data(hexcore::MessageModel::RoleRole).toString();
    });
    // El acceso desde el móvil: no escucha nada hasta que se enciende en Ajustes.
    // Con la cuenta de este Hex (la misma para el motor prestado). Si se
    // olvida la contraseña de un equipo sin pantalla, `--reset-account`.
    hexcore::RemoteAccount account;
    hexcore::RemoteServer remote(&chat, &store);
    if (data.exists()) {
        account.open(data.filePath(QStringLiteral("remote-account.json")));
        if (parser.isSet(QStringLiteral("reset-account"))) {
            account.reset();
            qInfo().noquote() << "acceso externo: cuenta borrada (--reset-account)";
        }
        remote.openDevices(data.filePath(QStringLiteral("remote-devices.json")));
    }
    remote.setAccount(&account);
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    // Al iniciar sesión arranca escondido, si cerrar lo deja en segundo plano
    // (si no, no habría cómo llegar a la ventana).
    const bool hidden = parser.isSet(QStringLiteral("background")) && settings.keepInBackground();
    hexui::loadMainWindow(engine, chat, settings, storageError, memoryStore.isOpen() ? &memory : nullptr, &remote,
                          hidden);
    std::unique_ptr<hexui::Background> background;
    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0)))
        background = std::make_unique<hexui::Background>(window, settings, hexui::Background::serverName(data));
    if (background)
        hexui::connectNotices(engine, *background);
    // Abrir Hex al iniciar sesión, como digan los ajustes (solo si está instalado).
    hexui::SystemStart systemStart(hexui::SystemStart::installedProgram(), hexui::SystemStart::defaultPlace());
    systemStart.follow(settings);
    // El modelo no se carga al abrir: abrir Hex (o arrancar con el equipo) no
    // ocupa la tarjeta. Se carga al empezar a escribir.
    hexui::startChat(engine, chat, settings, true);
    // En Linux, al apagar el equipo o con `kill`: salir como al cerrarlo.
    hexcore::quitOnStopSignals();
    return app.exec();
}
