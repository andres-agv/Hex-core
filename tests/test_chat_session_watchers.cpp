// Los observadores desde el agente: el modelo los crea con permiso, investiga,
// los repite y los borra, y se entera de cómo están aunque se haya soltado la
// conversación. Con el runtime de mentira y HexHost, que es quien lo une todo.
#include "chat_session_fixture.hpp"

#include <QJsonDocument>
#include <QRegularExpression>

#include "hexcore/hex_host.hpp"
#include "hexcore/settings.hpp"
#include "watcher_fixture.hpp"

namespace {

QJsonObject watchers(const QJsonObject& arguments) {
    return {{"name", "watchers"}, {"arguments", arguments}};
}

QStringList script(const QJsonArray& steps, const QString& context = QStringLiteral("30000")) {
    return {"--bos", "<bos>", "--ctx", context, "--tools", "--calls",
            QString::fromUtf8(QJsonDocument(steps).toJson(QJsonDocument::Compact))};
}

// Un Hex sin ventana, con su carpeta de datos y sin salir a la red.
struct Hex {
    QTemporaryDir dir;
    hexcore::Settings settings;
    ChatSession chat;
    std::unique_ptr<hexcore::HexHost> host;

    explicit Hex(const QStringList& tools = {"run_command", "watchers"}) {
        settings.open(dir.filePath("settings.ini"));
        settings.setCatalogUrl({});
        settings.setAgentTools(tools);
        host = std::make_unique<hexcore::HexHost>(chat, settings);
        chat.setMode(QStringLiteral("agent"));
    }
    hexcore::Watchers& list() { return *host->watchers(); }
    // Contesta a los permisos que salgan (cuántos fueron) hasta que acaba.
    int finish(bool allow = true) {
        int asked = 0;
        (void)QTest::qWaitFor([&] {
            if (!chat.permission().isEmpty()) {
                ++asked;
                chat.answerPermission(allow);
            }
            return chat.state() == ChatSession::State::Ready;
        }, 60000);
        return asked;
    }
};

}

class ChatSessionWatchersTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { qputenv("HEXCORE_UPDATE_MANIFEST", "off"); }

    // Crear enseña el comando y la duración y pregunta siempre, también con
    // «Aceptar lo seguro».
    void crearPreguntaSiempre() {
        Hex hex;
        hex.chat.setAcceptSafe(true);
        const QString command = watching("mirando");
        QVERIFY(startReady(hex.chat, script({watchers({{"action", "create"}, {"name", "la web"}, {"purpose", "Ver si cae"},
                                                       {"command", command}, {"mode", "always"}})})));
        hex.chat.send(QStringLiteral("vigila la web siempre"));
        QTRY_VERIFY_WITH_TIMEOUT(!hex.chat.permission().isEmpty(), 10000);
        const QVariantMap asked = hex.chat.permission();
        QCOMPARE(asked.value("command").toString(), command);
        QVERIFY(asked.value("text").toString().contains(QStringLiteral("no time limit")));
        QCOMPARE(hex.list().all().size(), 0);
        QCOMPARE(hex.finish(true), 1);
        QCOMPARE(hex.list().activeCount(), 1);
        QVERIFY(textAt(hex.chat, 1).contains(QStringLiteral("active, always on")));
        QVERIFY(textAt(hex.chat, 1).contains(QStringLiteral("mirando")));
    }

    void siDiceQueNoNoCorreNada() {
        Hex hex;
        QVERIFY(startReady(hex.chat, script({watchers({{"action", "create"}, {"name", "x"}, {"command", watching("x")}})})));
        hex.chat.send(QStringLiteral("vigila"));
        QCOMPARE(hex.finish(false), 1);
        QVERIFY(hex.list().all().isEmpty());
        QVERIFY(textAt(hex.chat, 1).contains(QStringLiteral("chose not to leave that running")));
    }

    // Investiga: calcula el tiempo, mira, se queda corto, repite con más y, con
    // lo que buscaba, lo borra. Solo pregunta la primera vez.
    void investigaRepiteYBorra() {
        Hex hex;
        hex.list().setMinuteForTests(3500);
        QVERIFY(startReady(hex.chat, script({
            watchers({{"action", "create"}, {"name", "la caché"}, {"command", watching("vista")}, {"minutes", 1}}),
            watchers({{"action", "read"}, {"id", 1}, {"wait", 30}}),
            watchers({{"action", "resume"}, {"id", 1}, {"minutes", "20"}}),
            watchers({{"action", "delete"}, {"id", "#1"}})})));
        hex.chat.send(QStringLiteral("mira quién llena la caché"));
        QCOMPARE(hex.finish(), 1);
        const QString answer = textAt(hex.chat, 1);
        QVERIFY2(answer.contains(QStringLiteral("its time ran out")), qPrintable(answer));
        QVERIFY(answer.contains(QStringLiteral("resume it with more minutes")));
        QVERIFY(answer.contains(QStringLiteral("stopped and deleted")));
        QVERIFY(hex.list().all().isEmpty());
    }

    // El que falla nada más arrancar lo dice en el acto, con su salida.
    void elQueFallaSeSabeAlMomento() {
        Hex hex;
        QVERIFY(startReady(hex.chat, script({watchers({{"action", "create"}, {"name", "x"}, {"command", ending("no hay red", 2)},
                                                       {"wait", 20}})})));
        hex.chat.send(QStringLiteral("vigila"));
        QCOMPARE(hex.finish(), 1);
        QVERIFY2(textAt(hex.chat, 1).contains(QStringLiteral("with exit code 2")), qPrintable(textAt(hex.chat, 1)));
        QVERIFY(textAt(hex.chat, 1).contains(QStringLiteral("no hay red")));
    }

    // El modelo se llena y se sueltan los mensajes antiguos: en el mensaje
    // siguiente sabe que sigue ahí, y lo para sin preguntar.
    void loSabeAunqueSeSuelteLaConversacion() {
        Hex hex;
        hexcore::Watcher w = wanted("la web", watching("código 200"), "always", 0, 0);
        const qint64 id = hex.list().create(w, nullptr);
        QVERIFY(id);
        QVERIFY(startReady(hex.chat, script({}, QStringLiteral("9000"))));
        for (int i = 0; i < 12 && hex.chat.trimmedMessages() == 0; ++i) {
            hex.chat.send(QStringLiteral("cuenta algo %1 ").arg(i) + QString(400, QLatin1Char('x')));
            QCOMPARE(hex.finish(), 0);
        }
        QVERIFY(hex.chat.trimmedMessages() > 0);
        hex.chat.send(QStringLiteral("¿sigue?"));
        hex.finish();
        const QString answer = textAt(hex.chat, hex.chat.messages()->rowCount() - 1);
        QVERIFY2(answer.contains(QStringLiteral("#%1 \"la web\": active, always on").arg(id)), qPrintable(answer));

        QSignalSpy closed(&hex.chat, &ChatSession::stateChanged);
        hex.chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                         script({watchers({{"action", "stop"}, {"id", id}})}));
        QVERIFY(QTest::qWaitFor([&] { return closed.size() > 1 && hex.chat.state() == ChatSession::State::Ready; }, 10000));
        hex.chat.send(QStringLiteral("páralo"));
        QCOMPARE(hex.finish(), 0);
        QCOMPARE(hex.list().find(id)->state, QStringLiteral("stopped"));
        QCOMPARE(hex.list().find(id)->reason, QStringLiteral("model"));
    }

    // Al modelo no se le dice que está parado o borrado hasta que lo está.
    void pararloEsperaAQueAcabe() {
        Hex hex;
        const qint64 id = hex.list().create(wanted("x", stubborn(), "always"), nullptr);
        QVERIFY(id);
        QTRY_VERIFY_WITH_TIMEOUT(hex.list().output(id).contains(QStringLiteral("hijo")), 20000);
        const qint64 child = QRegularExpression("hijo (\\d+)\\.").match(hex.list().output(id)).captured(1).toLongLong();
        QVERIFY(child && alive(child));
        QVERIFY(startReady(hex.chat, script({watchers({{"action", "stop"}, {"id", id}}),
                                             watchers({{"action", "delete"}, {"id", id}})})));
        hex.chat.send(QStringLiteral("páralo"));
        QCOMPARE(hex.finish(), 0);
        QVERIFY(!alive(child));
        const QString answer = textAt(hex.chat, 1);
        QVERIFY2(answer.contains(QStringLiteral("Stopped. It stays in the list")), qPrintable(answer));
        QVERIFY2(answer.contains(QStringLiteral("was deleted")), qPrintable(answer));
        QVERIFY(hex.list().all().isEmpty());
    }

    // Uno que no escribe nada: se le dice que mire su script, con él delante, en
    // vez de dejarle esperando.
    void elCalladoSeRevisa() {
        Hex hex;
#ifdef Q_OS_WIN
        const QString silent = QStringLiteral("Start-Sleep -Seconds 120");
#else
        const QString silent = QStringLiteral("sleep 120");
#endif
        QVERIFY(startReady(hex.chat, script({watchers({{"action", "create"}, {"name", "x"}, {"command", silent}, {"wait", 16}})})));
        hex.chat.send(QStringLiteral("vigila"));
        QCOMPARE(hex.finish(), 1);
        QVERIFY2(textAt(hex.chat, 1).contains(QStringLiteral("its script is probably wrong")), qPrintable(textAt(hex.chat, 1)));
        QVERIFY(textAt(hex.chat, 1).contains(QStringLiteral("Its script:\n") + silent));
    }

    // Parar la respuesta mientras espera no lo para ni se olvida: ya lo aprobó.
    void pararLaRespuestaNoLoPierde() {
        Hex hex;
        QVERIFY(startReady(hex.chat, script({watchers({{"action", "create"}, {"name", "x"}, {"command", watching("x")},
                                                       {"wait", 60}})})));
        hex.chat.send(QStringLiteral("vigila"));
        QTRY_VERIFY_WITH_TIMEOUT(!hex.chat.permission().isEmpty(), 10000);
        hex.chat.answerPermission(true);
        QCOMPARE(hex.list().activeCount(), 1);
        hex.chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(hex.chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(hex.list().activeCount(), 1);
    }

    // Lo que paró la persona, y lo aprobado para una sola vez, no vuelve a
    // arrancar sin preguntarle.
    void loQueParoLaPersonaPregunta() {
        Hex hex;
        const qint64 id = hex.list().create(wanted("x", watching("x")), nullptr);
        QVERIFY(hex.list().stopByPerson(double(id)));
        QTRY_VERIFY_WITH_TIMEOUT(!hex.list().find(id)->active(), 10000);
        QVERIFY(startReady(hex.chat, script({watchers({{"action", "resume"}, {"id", id}})})));
        hex.chat.send(QStringLiteral("síguelo"));
        QCOMPARE(hex.finish(false), 1);
        QCOMPARE(hex.list().activeCount(), 0);
    }

    // Con un modelo de verdad (HEXCORE_RUNTIME y HEXCORE_MODEL): que elija él
    // la duración, mire lo que salió y lo quite al acabar. Se lee, no se juzga:
    // deja en el informe lo que hizo.
    void conUnModeloDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME");
        const QString model = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("solo con HEXCORE_RUNTIME y HEXCORE_MODEL");
        Hex hex;
        QTemporaryDir watched;
        hex.chat.start(runtime, model, {"--ctx", "16000"});
        QTRY_COMPARE_WITH_TIMEOUT(hex.chat.state(), ChatSession::State::Ready, 120000);
        // Algo que tarda más de una mirada en verse.
        QTimer writer;
        int n = 0;
        connect(&writer, &QTimer::timeout, this, [&] {
            QFile file(watched.filePath(QStringLiteral("informe_%1.tmp").arg(++n)));
            if (file.open(QIODevice::WriteOnly))
                file.write(QByteArray(1000 * n, 'x'));
        });
        writer.start(25000);
        const auto say = [&](const QString& text) {
            hex.chat.send(text);
            int asked = 0;
            (void)QTest::qWaitFor([&] {
                if (!hex.chat.permission().isEmpty()) {
                    ++asked;
                    qInfo().noquote() << "permiso:" << hex.chat.permission().value("title").toString()
                                      << hex.chat.permission().value("command").toString()
                                      << hex.chat.permission().value("text").toString();
                    hex.chat.answerPermission(true);
                }
                return hex.chat.state() == ChatSession::State::Ready;
            }, 280000);
            qInfo().noquote() << "persona:" << text << "\npermisos:" << asked << "\nmodelo:"
                              << textAt(hex.chat, hex.chat.messages()->rowCount() - 1);
            for (const hexcore::Watcher& w : hex.list().all())
                qInfo().noquote() << "lista:" << w.id << w.name << w.mode << w.minutes << w.state << w.reason;
        };
        say(QStringLiteral("Algo va creando ficheros en %1 cada cierto tiempo. Déjalo vigilado con un observador hasta "
                           "saber cada cuánto aparecen y, cuando lo sepas, quita el observador.")
                .arg(QDir::toNativeSeparators(watched.path())));
        QCOMPARE(hex.chat.state(), ChatSession::State::Ready);
        say(QStringLiteral("Ahora vigila siempre esa carpeta y apunta cada fichero nuevo."));
        say(QStringLiteral("¿Qué observadores tienes puestos?"));
        QCOMPARE(hex.chat.state(), ChatSession::State::Ready);
    }

    // Al cerrar Hex su herramienta sale del catálogo, y eso no es quitarla.
    void cerrarHexNoLaQuita() {
        Hex hex;
        QVERIFY(hex.chat.agentTools().contains("watchers"));
        hex.host.reset();
        QVERIFY(hex.settings.agentTools().contains("watchers"));
    }

    // Sin ella puesta, ni se le ofrece ni se le cuenta nada.
    void apagadaNoSeLeCuenta() {
        Hex hex({"run_command"});
        QVERIFY(!hex.chat.agentTools().contains("watchers"));
        QVERIFY(hex.list().create(wanted("la web", watching("x"), "always", 0, 0), nullptr));
        QVERIFY(startReady(hex.chat, script({})));
        hex.chat.send(QStringLiteral("hola"));
        hex.finish();
        QVERIFY(!textAt(hex.chat, 1).contains(QStringLiteral("your watchers")));
    }
};

QTEST_MAIN(ChatSessionWatchersTest)
#include "test_chat_session_watchers.moc"
