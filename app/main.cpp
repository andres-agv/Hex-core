#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QStandardPaths>

#include "backend.hpp"
#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/version.hpp"

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("Hex-core"));
    QGuiApplication::setApplicationVersion(hexcore::version());

    // Mientras no haya pantalla de ajustes, el motor y el modelo se dan al lanzar.
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions({
        {QStringLiteral("runtime"), QStringLiteral("Path to helios_runtime."), QStringLiteral("file"),
         qEnvironmentVariable("HEXCORE_RUNTIME")},
        {QStringLiteral("model"), QStringLiteral("Path to the HNF model."), QStringLiteral("file"),
         qEnvironmentVariable("HEXCORE_MODEL")},
        {QStringLiteral("ctx"), QStringLiteral("Context size in tokens, or auto to let the engine choose."),
         QStringLiteral("tokens"), QStringLiteral("auto")},
        {QStringLiteral("lang"), QStringLiteral("Interface language: en or es."), QStringLiteral("code")},
        {QStringLiteral("data"), QStringLiteral("Folder where conversations are kept."), QStringLiteral("folder"),
         QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)},
    });
    parser.process(app);
    const QString runtime = parser.value(QStringLiteral("runtime"));
    const QString model = parser.value(QStringLiteral("model"));
    const bool configured = !runtime.isEmpty() && !model.isEmpty();

    hexui::installTranslation(parser.isSet(QStringLiteral("lang"))
                                  ? QLocale(parser.value(QStringLiteral("lang")))
                                  : QLocale());

    // Las conversaciones, en un fichero de la carpeta de datos del usuario. Si no
    // se puede abrir se conversa igual, sin guardar, y la ventana lo dice.
    hexcore::ConversationStore store;
    QString storageError;
    const QDir data(parser.value(QStringLiteral("data")));
    if (!data.mkpath(QStringLiteral(".")))
        storageError = QDir::toNativeSeparators(data.absolutePath());
    else
        store.open(data.filePath(QStringLiteral("conversations.db")), &storageError);

    hexcore::ChatSession chat;
    chat.setStore(&store);
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    hexui::loadMainWindow(engine, chat, configured, storageError);
    if (configured)
        chat.start(runtime, model, {QStringLiteral("--ctx"), parser.value(QStringLiteral("ctx"))});
    return app.exec();
}
