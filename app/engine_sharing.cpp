#include "engine_sharing.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QTimer>

namespace hexui {

namespace {
// Lo más que se espera a que este equipo suelte su modelo antes de prestar el motor.
constexpr int kRoomMs = 20000;
}

EngineSharing wireEngineSharing(QQmlApplicationEngine& engine, hexcore::ChatSession& chat,
                                hexcore::Settings& settings, hexcore::ModelLibrary* models,
                                hexcore::RemoteAccount* account) {
    qmlRegisterUncreatableType<hexcore::EngineServer>("HexCore.Backend", 1, 0, "EngineServer",
                                                      QStringLiteral("lo crea la aplicación"));
    qmlRegisterUncreatableType<hexcore::EngineLink>("HexCore.Backend", 1, 0, "EngineLink",
                                                    QStringLiteral("lo crea la aplicación"));
    EngineSharing sharing;

    // Prestar el de este equipo: su motor y su carpeta de modelos, nunca lo del otro.
    auto* lender = new hexcore::EngineServer(&engine);
    sharing.lender = lender;
    if (!settings.dataFolder().isEmpty())
        lender->openDevices(QDir(settings.dataFolder()).filePath(QStringLiteral("engine-devices.json")));
    // La misma cuenta que la del móvil.
    lender->setAccount(account);
    const auto followLocal = [lender, &settings, models] {
        lender->setRuntime(settings.runtimePath());
        lender->setModelsFolder(models->folder());
        lender->setChosenModels({settings.modelPath(), settings.imageModelPath()});
    };
    followLocal();
    QObject::connect(&settings, &hexcore::Settings::engineChanged, lender, followLocal);
    QObject::connect(&settings, &hexcore::Settings::imageModelChanged, lender, followLocal);
    QObject::connect(models, &hexcore::ModelLibrary::folderChanged, lender, followLocal);
    lender->setKindOf([models](const QString& file) {
        return models->kindOf(file) == QLatin1String("image") ? QStringLiteral("image") : QStringLiteral("text");
    });
    // Antes del primer motor prestado, este equipo suelta el suyo (como tras un
    // rato sin uso) y se espera a que lo haya soltado.
    lender->setMakeRoom([&chat](std::function<void()> done) {
        chat.releaseEngine();
        auto* timer = new QTimer(&chat);
        auto* clock = new QElapsedTimer();
        clock->start();
        timer->setInterval(200);
        QObject::connect(timer, &QTimer::timeout, &chat, [&chat, timer, clock, done] {
            // Un motor de otro equipo no ocupa esta tarjeta.
            if (chat.runtime().running() && !chat.runtime().remote() && !clock->hasExpired(kRoomMs))
                return;
            timer->stop();
            timer->deleteLater();
            delete clock;
            done();
        });
        timer->start();
    });
    const auto followLend = [lender, &settings] { lender->setEnabled(settings.lendEngine()); };
    followLend();
    QObject::connect(&settings, &hexcore::Settings::lendEngineChanged, lender, followLend);
    QObject::connect(lender, &hexcore::EngineServer::lendingChanged, lender, [lender] {
        qInfo().noquote() << "prestar el motor:" << (lender->lentTo().isEmpty() ? QStringLiteral("nadie") : lender->lentTo());
    });

    // Usar el de otro: al abrir, qué modelos tiene, si ya está emparejado.
    auto* link = new hexcore::EngineLink(&settings, &engine);
    sharing.link = link;
    if (settings.remoteEngine() && settings.remotePaired())
        QTimer::singleShot(500, link, [link] { link->refreshModels(); });
    QObject::connect(&settings, &hexcore::Settings::engineChanged, link, [link, &settings] {
        if (settings.remoteEngine() && settings.remotePaired() && link->modelsState() == QLatin1String("idle"))
            link->refreshModels();
    });
    return sharing;
}

}
