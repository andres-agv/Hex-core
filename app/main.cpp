#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include "hexcore/version.hpp"

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("Hex-core"));
    QGuiApplication::setApplicationVersion(hexcore::version());

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("HexCore", "Main");
    return app.exec();
}
