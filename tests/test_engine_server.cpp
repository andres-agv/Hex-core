// Prestar el motor a otro equipo: `EngineServer` en este, `EngineLink` y
// `RuntimeClient` como si fueran el otro, por la red de verdad (127.0.0.1) y
// con el motor de mentira.

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/chat_session.hpp"
#include "hexcore/remote/engine_link.hpp"
#include "hexcore/remote/engine_server.hpp"
#include "hexcore/remote/remote_account.hpp"
#include "hexcore/remote/remote_network.hpp"
#include "hexcore/runtime_client.hpp"
#include "hexcore/settings.hpp"

using namespace hexcore;

namespace {

QJsonArray userMessage(const QString& text) {
    return {QJsonObject{{"role", "user"}, {"content", text}}};
}

// Un equipo que presta su motor: el de mentira, con dos modelos en su carpeta.
struct Lender {
    QTemporaryDir folder;
    EngineServer server;
    Lender() {
        for (const char* name : {"modelo.hnf", "flux-imagen.hnf"}) {
            QFile file(folder.filePath(QString::fromLatin1(name)));
            if (file.open(QIODevice::WriteOnly))
                file.write("hnf");
        }
        server.setRuntime(QStringLiteral(FAKE_RUNTIME));
        server.setModelsFolder(folder.path());
        server.setKindOf([](const QString& file) {
            return file.contains(QLatin1String("flux")) ? QStringLiteral("image") : QStringLiteral("text");
        });
        server.setAnyPeerForTests(true);
        server.setPortsForTests(0, 0);
        server.setEnabled(true);
    }
};

// Un equipo que usa el motor de otro: sus ajustes y su enlace.
struct Borrower {
    QTemporaryDir folder;
    Settings settings;
    EngineLink link{&settings};
    Borrower() {
        settings.open(folder.filePath(QStringLiteral("settings.ini")));
        link.setSelfAllowedForTests(true);
    }
    bool pairWith(const EngineServer& server) {
        QSignalSpy paired(&link, &EngineLink::paired);
        link.pair(QStringLiteral("127.0.0.1"), server.port());
        return paired.wait(5000);
    }
    QStringList arguments(const QString& model = QStringLiteral("modelo.hnf")) const {
        return {QStringLiteral("--model"), model, QStringLiteral("--ctx"), QStringLiteral("auto")};
    }
};

// Alguien en medio de la red: pasa todo de un lado a otro y se queda copia.
struct Eavesdropper {
    QTcpServer server;
    QByteArray seen;
    explicit Eavesdropper(int target) {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this, target] {
            while (QTcpSocket* inner = server.nextPendingConnection()) {
                auto* outer = new QTcpSocket(inner);
                auto* early = new QByteArray;
                QObject::connect(inner, &QObject::destroyed, [early] { delete early; });
                QObject::connect(outer, &QTcpSocket::connected, outer, [outer, early] { outer->write(std::exchange(*early, {})); });
                QObject::connect(inner, &QTcpSocket::readyRead, outer, [this, inner, outer, early] {
                    const QByteArray data = inner->readAll();
                    seen += data;
                    if (outer->state() == QAbstractSocket::ConnectedState)
                        outer->write(data);
                    else
                        *early += data;
                });
                QObject::connect(outer, &QTcpSocket::readyRead, inner, [this, inner, outer] {
                    const QByteArray data = outer->readAll();
                    seen += data;
                    inner->write(data);
                });
                QObject::connect(outer, &QTcpSocket::disconnected, inner, &QTcpSocket::disconnectFromHost);
                QObject::connect(inner, &QTcpSocket::disconnected, inner, &QObject::deleteLater);
                outer->connectToHost(QHostAddress::LocalHost, quint16(target));
            }
        });
    }
};

bool startReady(RuntimeClient& client, const QString& address, const QStringList& arguments) {
    QSignalSpy ready(&client, &RuntimeClient::ready);
    client.start(address, arguments);
    return ready.wait(8000);
}

}

class EngineServerTest : public QObject {
    Q_OBJECT
private slots:
    void elPrimeroSeEmparejaYUsaElMotor() {
        Lender lender;
        QVERIFY(lender.server.listening());
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        QVERIFY(borrower.settings.remotePaired());
        QCOMPARE(lender.server.devices().size(), 1);

        borrower.settings.setRemoteModel(QStringLiteral("modelo.hnf"));
        borrower.settings.setRemoteEngine(true);
        QVERIFY(borrower.settings.activeConfigured());
        const QString address = borrower.settings.activeRuntime();
        QVERIFY(RuntimeClient::isRemote(address));

        RuntimeClient client;
        QVERIFY(startReady(client, address, borrower.arguments()));
        QVERIFY(client.remote());
        QCOMPARE(client.model().architecture, QStringLiteral("fake"));
        QTRY_VERIFY(!lender.server.lentTo().isEmpty());

        // Un turno de ida y vuelta, como con el motor en este equipo.
        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QString text;
        connect(&client, &RuntimeClient::textDelta, this, [&text](const QString&, const QString& piece) { text += piece; });
        QVERIFY(!client.sendTurn(userMessage(QStringLiteral("hola por la red"))).isEmpty());
        QVERIFY(completed.wait(5000));
        QVERIFY(text.contains(QStringLiteral("hola por la red")));

        // Cerrarlo lo cierra también al otro lado.
        QSignalSpy stopped(&client, &RuntimeClient::stopped);
        client.shutdown();
        QVERIFY(stopped.wait(5000));
        QTRY_VERIFY(lender.server.lentTo().isEmpty());
    }

    // Con el motor de otro equipo, el modelo de imagen es un fichero de
    // allí: aquí no existe, y aun así se le ofrece create_image al modelo.
    void conMotorPrestadoSeOfrecenImagenes() {
        Lender lender;
        lender.server.setExtraArgumentsForTests({QStringLiteral("--bos"), QStringLiteral("<bos>"), QStringLiteral("--tools")});
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        ChatSession chat;
        chat.setImageModel(QStringLiteral("flux-imagen.hnf"));
        chat.start(RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), QStringLiteral("modelo.hnf"), {});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(chat.canUseTools());
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QString answer = chat.messages()->data(chat.messages()->index(chat.messages()->rowCount() - 1),
                                                     MessageModel::TextRole).toString();
        QVERIFY2(answer.contains(QStringLiteral("create_image")), qPrintable(answer.left(300)));
    }

    void lasImagenesLleganEnteras() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient client;
        QVERIFY(startReady(client, RuntimeClient::remoteAddress(borrower.settings.remoteHosts()),
                           {QStringLiteral("--model"), QStringLiteral("flux-imagen.hnf")}));
        QCOMPARE(client.model().kind, QStringLiteral("image"));
        QSignalSpy received(&client, &RuntimeClient::imageReceived);
        client.requestImage({{"prompt", "un caballo"}, {"width", 512}, {"height", 256}});
        QVERIFY(received.wait(8000));
        QCOMPARE(received.first().at(2).toByteArray().size(), 512 * 256 * 3);
        // Y la conexión sigue sirviendo tras los bytes de la imagen.
        QSignalSpy again(&client, &RuntimeClient::imageReceived);
        client.requestImage({{"prompt", "otro caballo"}, {"width", 256}, {"height", 256}});
        QVERIFY(again.wait(8000));
        QCOMPARE(again.first().at(2).toByteArray().size(), 256 * 256 * 3);
    }

    // Con cuenta: el primero de casa la crea al entrar; los demás, con la
    // contraseña. Por Tailscale no se crea (aquí no se puede fingir).
    void seEntraConLaCuenta() {
        Lender lender;
        RemoteAccount account;
        account.setIterationsForTests(1000);
        lender.server.setAccount(&account);
        Borrower first, second;
        // La búsqueda dice que aún no tiene cuenta.
        first.link.setDiscoveryTargetsForTests({{QHostAddress::LocalHost, lender.server.discoveryPort()}});
        first.link.discover();
        QTRY_COMPARE_WITH_TIMEOUT(first.link.servers().size(), 1, 3000);
        QCOMPARE(first.link.servers().first().toMap().value(QStringLiteral("account")).toBool(), false);

        // Sin crearla, no; creándola, sí.
        first.link.pair(QStringLiteral("127.0.0.1"), lender.server.port(), QStringLiteral("andres"), QStringLiteral("secreta-123"));
        QTRY_VERIFY_WITH_TIMEOUT(!first.link.pairing(), 5000);
        QVERIFY(!first.link.pairError().isEmpty());
        QSignalSpy paired(&first.link, &EngineLink::paired);
        first.link.pair(QStringLiteral("127.0.0.1"), lender.server.port(), QStringLiteral("andres"),
                        QStringLiteral("secreta-123"), true);
        QVERIFY(paired.wait(5000));
        QVERIFY(account.exists());

        // El segundo, con la contraseña mala no; con la buena, sí.
        second.link.pair(QStringLiteral("127.0.0.1"), lender.server.port(), QStringLiteral("andres"), QStringLiteral("mala-mala"));
        QTRY_VERIFY_WITH_TIMEOUT(!second.link.pairing(), 5000);
        QVERIFY(second.link.pairError().contains(QStringLiteral("password")));
        QVERIFY(!second.settings.remotePaired());
        QSignalSpy secondPaired(&second.link, &EngineLink::paired);
        second.link.pair(QStringLiteral("127.0.0.1"), lender.server.port(), QStringLiteral("andres"), QStringLiteral("secreta-123"));
        QVERIFY(secondPaired.wait(5000));
        QCOMPARE(lender.server.devices().size(), 2);

        // Cambiar la contraseña los echa a los dos.
        QVERIFY(account.change(QStringLiteral("andres"), QStringLiteral("nueva-12345")));
        QVERIFY(lender.server.devices().isEmpty());
    }

    // Sin cuenta (pruebas): el segundo entra igual que el primero.
    void elSegundoEntraSinPedirNada() {
        Lender lender;
        Borrower first, second;
        QVERIFY(first.pairWith(lender.server));
        QVERIFY(second.pairWith(lender.server));
        QCOMPARE(lender.server.devices().size(), 2);
    }

    void sinClaveBuenaNoHayMotor() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient::setRemoteKey(QStringLiteral("una clave inventada"));
        RuntimeClient client;
        QSignalSpy failed(&client, &RuntimeClient::failed);
        client.start(RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), borrower.arguments());
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.first().first().toString().contains(QStringLiteral("does not know this one")));
        QVERIFY(!client.running());
        RuntimeClient::setRemoteKey(borrower.settings.remoteKey());
    }

    // Lo está usando su dueño (el Estudio generando): no se presta hasta que
    // acabe.
    void enUsoNoSePresta() {
        Lender lender;
        bool busy = true;
        lender.server.setInUse([&busy] { return busy; });
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        const QString address = RuntimeClient::remoteAddress(borrower.settings.remoteHosts());
        {
            RuntimeClient client;
            QSignalSpy failed(&client, &RuntimeClient::failed);
            client.start(address, borrower.arguments());
            QVERIFY(failed.wait(5000));
            QVERIFY(!client.running());
            QVERIFY(lender.server.lentTo().isEmpty());
        }
        busy = false;
        RuntimeClient client;
        QVERIFY(startReady(client, address, borrower.arguments()));
    }

    void soloModelosDeSuCarpeta() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient client;
        QSignalSpy failed(&client, &RuntimeClient::failed);
        // Una ruta de este equipo: al otro solo le llega el nombre, que allí no está.
        client.start(RuntimeClient::remoteAddress(borrower.settings.remoteHosts()),
                     borrower.arguments(QStringLiteral("C:/en/este/equipo/otro.hnf")));
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.first().first().toString().contains(QStringLiteral("otro.hnf")));
    }

    // El modelo que el otro tiene elegido fuera de su carpeta (con «Examinar…»)
    // también se ofrece y se presta; otro de esa carpeta, no.
    void tambienElModeloElegidoFueraDeLaCarpeta() {
        Lender lender;
        QTemporaryDir elsewhere;
        for (const char* name : {"inklin-mini.hnf", "suelto.hnf"}) {
            QFile file(elsewhere.filePath(QString::fromLatin1(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("hnf");
        }
        lender.server.setChosenModels({elsewhere.filePath(QStringLiteral("inklin-mini.hnf")), QString()});
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        QTRY_COMPARE_WITH_TIMEOUT(borrower.link.modelsState(), QStringLiteral("ok"), 5000);
        QStringList files;
        for (const QVariant& model : borrower.link.models())
            files.append(model.toMap().value(QStringLiteral("file")).toString());
        QVERIFY(files.contains(QStringLiteral("inklin-mini.hnf")));
        QVERIFY(!files.contains(QStringLiteral("suelto.hnf")));
        QCOMPARE(files.size(), 3);

        RuntimeClient::setRemoteKey(borrower.settings.remoteKey());
        RuntimeClient client;
        QVERIFY(startReady(client, RuntimeClient::remoteAddress(borrower.settings.remoteHosts()),
                           borrower.arguments(QStringLiteral("inklin-mini.hnf"))));
        RuntimeClient refused;
        QSignalSpy failed(&refused, &RuntimeClient::failed);
        refused.start(RuntimeClient::remoteAddress(borrower.settings.remoteHosts()),
                      borrower.arguments(QStringLiteral("suelto.hnf")));
        QVERIFY(failed.wait(5000));
    }

    // Emparejado con este mismo equipo: no enseña sus modelos como si fueran
    // de otro, lo dice.
    void emparejadoConsigoMismoLoDice() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        QTRY_COMPARE_WITH_TIMEOUT(borrower.link.modelsState(), QStringLiteral("ok"), 5000);
        borrower.link.setSelfAllowedForTests(false);
        borrower.link.refreshModels();
        QTRY_COMPARE_WITH_TIMEOUT(borrower.link.modelsState(), QStringLiteral("error"), 5000);
        QVERIFY(borrower.link.models().isEmpty());
        QVERIFY(borrower.link.modelsError().contains(QStringLiteral("same computer")));
    }

    // Con HEXCORE_ENGINE_TRACE, lo que el otro equipo manda a su motor queda
    // tal cual en un fichero, para volver a dárselo al motor.
    void laTrazaGuardaLoQueVaAlMotor() {
        QTemporaryDir traces;
        qputenv("HEXCORE_ENGINE_TRACE", traces.path().toUtf8());
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient::setRemoteKey(borrower.settings.remoteKey());
        RuntimeClient client;
        QVERIFY(startReady(client, RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), borrower.arguments()));
        QSignalSpy stopped(&client, &RuntimeClient::stopped);
        client.shutdown();
        QVERIFY(stopped.wait(8000));
        qunsetenv("HEXCORE_ENGINE_TRACE");
        const QStringList files = QDir(traces.path()).entryList({QStringLiteral("prestado-*.ndjson")}, QDir::Files);
        QCOMPARE(files.size(), 1);
        QFile trace(QDir(traces.path()).filePath(files.first()));
        QVERIFY(trace.open(QIODevice::ReadOnly));
        QVERIFY(trace.readAll().contains("\"shutdown\""));
    }

    void diceQueModelosTiene() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        QTRY_COMPARE_WITH_TIMEOUT(borrower.link.modelsState(), QStringLiteral("ok"), 5000);
        QCOMPARE(borrower.link.models().size(), 2);
        QVERIFY(borrower.link.serverHasEngine());
        QCOMPARE(borrower.link.via(), QStringLiteral("lan"));
        QStringList kinds;
        for (const QVariant& model : borrower.link.models())
            kinds.append(model.toMap().value(QStringLiteral("kind")).toString());
        kinds.sort();
        QCOMPARE(kinds, (QStringList{QStringLiteral("image"), QStringLiteral("text")}));
    }

    void seEncuentraEnLaRed() {
        Lender lender;
        QVERIFY(lender.server.discoveryPort() > 0);
        Borrower borrower;
        borrower.link.setDiscoveryTargetsForTests({{QHostAddress::LocalHost, lender.server.discoveryPort()}});
        borrower.link.discover();
        QTRY_COMPARE_WITH_TIMEOUT(borrower.link.servers().size(), 1, 3000);
        const QVariantMap found = borrower.link.servers().first().toMap();
        QCOMPARE(found.value(QStringLiteral("port")).toInt(), lender.server.port());
        QTRY_VERIFY(!borrower.link.searching());
    }

    // Un equipo que contesta por varias tarjetas (aquí, por 127.0.0.1 y por su
    // dirección de casa) sale una vez.
    void unEquipoSaleUnaVezAunqueContesteVariasVeces() {
        const QStringList homes = hexcore::lanAddresses();
        if (homes.isEmpty())
            QSKIP("Este equipo no tiene red de casa");
        Lender lender;
        Borrower borrower;
        borrower.link.setDiscoveryTargetsForTests({{QHostAddress::LocalHost, lender.server.discoveryPort()},
                                                   {QHostAddress(homes.first()), lender.server.discoveryPort()}});
        borrower.link.discover();
        QTRY_VERIFY_WITH_TIMEOUT(!borrower.link.searching(), 4000);
        QCOMPARE(borrower.link.servers().size(), 1);
        QCOMPARE(borrower.link.servers().first().toMap().value(QStringLiteral("id")).toString(), hexcore::machineId());
    }

    void otroEquipoSeQuedaElMotor() {
        Lender lender;
        Borrower first, second;
        QVERIFY(first.pairWith(lender.server));
        QVERIFY(second.pairWith(lender.server));

        RuntimeClient::setRemoteKey(first.settings.remoteKey());
        RuntimeClient one;
        QVERIFY(startReady(one, RuntimeClient::remoteAddress(first.settings.remoteHosts()), first.arguments()));
        QSignalSpy cut(&one, &RuntimeClient::stopped);
        RuntimeClient::setRemoteKey(second.settings.remoteKey());
        RuntimeClient two;
        QVERIFY(startReady(two, RuntimeClient::remoteAddress(second.settings.remoteHosts()), second.arguments()));
        QTRY_VERIFY_WITH_TIMEOUT(!cut.isEmpty(), 5000);
        QVERIFY(two.running());
    }

    void siUnaDireccionNoContestaPruebaLaSiguiente() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient client;
        // La primera, un puerto donde no escucha nadie.
        QVERIFY(startReady(client,
                           RuntimeClient::remoteAddress({QStringLiteral("127.0.0.1:1"),
                                                         QStringLiteral("127.0.0.1:%1").arg(lender.server.port())}),
                           borrower.arguments()));
    }

    void antesDelPrimerMotorSeHaceSitio() {
        Lender lender;
        bool asked = false;
        std::function<void()> pending;
        lender.server.setMakeRoom([&asked, &pending](std::function<void()> done) {
            asked = true;
            pending = std::move(done);
        });
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient client;
        QSignalSpy ready(&client, &RuntimeClient::ready);
        client.start(RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), borrower.arguments());
        QTRY_VERIFY(asked);
        QTest::qWait(300);
        QCOMPARE(ready.size(), 0);
        pending();
        QVERIFY(ready.wait(5000));
    }

    void quitarElEquipoLeCortaElMotor() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient client;
        QVERIFY(startReady(client, RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), borrower.arguments()));
        QSignalSpy stopped(&client, &RuntimeClient::stopped);
        lender.server.removeDevice(lender.server.devices().first().toMap().value(QStringLiteral("id")).toString());
        QVERIFY(stopped.wait(5000));
    }

    // Alguien que escucha la red de casa no ve ni la contraseña, ni la clave
    // del equipo, ni la conversación.
    void porLaRedNoSeVeNada() {
        Lender lender;
        RemoteAccount account;
        account.setIterationsForTests(1000);
        account.create(QStringLiteral("andres"), QStringLiteral("secreta-123"));
        lender.server.setAccount(&account);
        Eavesdropper spy(lender.server.port());
        Borrower borrower;
        QSignalSpy paired(&borrower.link, &EngineLink::paired);
        borrower.link.pair(QStringLiteral("127.0.0.1"), spy.server.serverPort(), QStringLiteral("andres"),
                           QStringLiteral("secreta-123"));
        QVERIFY(paired.wait(5000));
        QCOMPARE(borrower.settings.remoteServerKey(), lender.server.identityKey());
        QTRY_COMPARE_WITH_TIMEOUT(borrower.link.modelsState(), QStringLiteral("ok"), 5000);

        RuntimeClient client;
        QVERIFY(startReady(client, RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), borrower.arguments()));
        QSignalSpy completed(&client, &RuntimeClient::turnCompleted);
        QString text;
        connect(&client, &RuntimeClient::textDelta, this, [&text](const QString&, const QString& piece) { text += piece; });
        QVERIFY(!client.sendTurn(userMessage(QStringLiteral("esto es privado"))).isEmpty());
        QVERIFY(completed.wait(5000));
        QVERIFY(text.contains(QStringLiteral("esto es privado")));

        QVERIFY(spy.seen.size() > 500);
        for (const QByteArray& secret : {QByteArray("secreta-123"), QByteArray("andres"), QByteArray("esto es privado"),
                                         borrower.settings.remoteKey().toUtf8(), QByteArray("hex_engine"),
                                         QByteArray("modelo.hnf"), QByteArray("\"type\"")})
            QVERIFY2(!spy.seen.contains(secret), secret.constData());
    }

    // En la dirección del equipo emparejado contesta otro (uno que se hace
    // pasar por él): ni se le pide el motor ni se le dice la clave.
    void siContestaOtroEquipoNoSeLeHabla() {
        Lender lender;
        Lender impostor;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        const QByteArray realKey = borrower.settings.remoteServerKey();
        QCOMPARE(realKey, lender.server.identityKey());
        QVERIFY(realKey != impostor.server.identityKey());
        borrower.settings.setRemoteServer(QStringLiteral("el de siempre"), QStringLiteral("127.0.0.1"), {},
                                          impostor.server.port(), borrower.settings.remoteKey(), realKey);
        borrower.link.refreshModels();
        QTRY_COMPARE_WITH_TIMEOUT(borrower.link.modelsState(), QStringLiteral("error"), 5000);
        QVERIFY2(borrower.link.modelsError().contains(QStringLiteral("not the one this was paired with")),
                 qPrintable(borrower.link.modelsError()));

        RuntimeClient client;
        QSignalSpy failed(&client, &RuntimeClient::failed);
        client.start(RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), borrower.arguments());
        QVERIFY(failed.wait(5000));
        QVERIFY2(failed.first().first().toString().contains(QStringLiteral("not the one this was paired with")),
                 qPrintable(failed.first().first().toString()));
        QVERIFY(!client.running());
        QVERIFY(impostor.server.lentTo().isEmpty());

        // Un emparejamiento de antes del cifrado no sabe con quién habla: no vale.
        borrower.settings.setRemoteServer(QStringLiteral("el de siempre"), QStringLiteral("127.0.0.1"), {},
                                          lender.server.port(), borrower.settings.remoteKey(), {});
        QVERIFY(!borrower.settings.remotePaired());
        RuntimeClient old;
        QSignalSpy refused(&old, &RuntimeClient::failed);
        old.start(RuntimeClient::remoteAddress(borrower.settings.remoteHosts()), borrower.arguments());
        QTRY_VERIFY_WITH_TIMEOUT(!refused.isEmpty(), 3000);
        QVERIFY(!old.running());
    }

    // Al emparejar aún no se sabe quién contesta: uno que manda sin parar y
    // sin acabar la línea no se lleva la memoria de este equipo.
    void unaRespuestaSinFinSeCorta() {
        QTcpServer flood;
        QVERIFY(flood.listen(QHostAddress::LocalHost));
        qsizetype sent = 0;
        bool cut = false;
        connect(&flood, &QTcpServer::newConnection, this, [&] {
            QTcpSocket* socket = flood.nextPendingConnection();
            auto cipher = std::make_shared<EngineCipher>(EngineCipher::server(EngineCipher::newIdentity()));
            connect(socket, &QTcpSocket::disconnected, this, [&cut] { cut = true; });
            connect(socket, &QTcpSocket::readyRead, socket, [&sent, socket, cipher] {
                QByteArray plain;
                QByteArray reply;
                if (!cipher->feed(socket->readAll(), &plain, &reply))
                    return;
                socket->write(reply);
                if (plain.isEmpty())
                    return;
                for (int i = 0; i < 64; ++i)
                    socket->write(cipher->seal(QByteArray(32 * 1024, 'x')));
                sent = 64 * 32 * 1024;
            });
        });
        Borrower borrower;
        borrower.link.pair(QStringLiteral("127.0.0.1"), flood.serverPort());
        QElapsedTimer clock;
        clock.start();
        QTRY_VERIFY_WITH_TIMEOUT(!borrower.link.pairing(), 6000);
        // Mucho antes de lo que se espera a una respuesta (8 s).
        QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
        // El otro lado se entera un instante después.
        QTRY_VERIFY(sent > 0 && cut);
        QVERIFY(!borrower.link.pairError().isEmpty());
        QVERIFY(!borrower.settings.remotePaired());
    }

    // Quien conecta y no se presenta no se queda con la conexión abierta.
    void unaConexionMudaSeCorta() {
        Lender lender;
        lender.server.setHelloTimeoutForTests(200);
        QTcpSocket mute;
        mute.connectToHost(QHostAddress::LocalHost, quint16(lender.server.port()));
        QVERIFY(mute.waitForConnected(3000));
        QTRY_COMPARE_WITH_TIMEOUT(mute.state(), QAbstractSocket::UnconnectedState, 3000);
        // Quien sí se presenta sigue entrando.
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
    }

    // El mismo equipo vuelve a pedir el motor sin que su conexión anterior
    // haya muerto: el de antes se cierra, no quedan dos.
    void elMismoEquipoNoSeQuedaConDosMotores() {
        Lender lender;
        Borrower borrower;
        QVERIFY(borrower.pairWith(lender.server));
        RuntimeClient::setRemoteKey(borrower.settings.remoteKey());
        const QString address = RuntimeClient::remoteAddress(borrower.settings.remoteHosts());
        RuntimeClient one;
        QVERIFY(startReady(one, address, borrower.arguments()));
        QSignalSpy cut(&one, &RuntimeClient::stopped);
        RuntimeClient two;
        QVERIFY(startReady(two, address, borrower.arguments()));
        QTRY_VERIFY_WITH_TIMEOUT(!cut.isEmpty(), 5000);
        QVERIFY(two.running());
        QTRY_COMPARE_WITH_TIMEOUT(lender.server.linksForTests(), 1, 5000);
    }

    // Quien no ha enseñado una clave buena no deja nada guardado aquí, por
    // mucho que mande detrás de su presentación; y las conexiones tienen tope.
    void sinClaveNoSeGuardaNadaYHayTopeDeConexiones() {
        Lender lender;
        RemoteAccount account;
        account.setIterationsForTests(200000);   // que comprobar tarde
        account.create(QStringLiteral("andres"), QStringLiteral("secreta-123"));
        lender.server.setAccount(&account);
        const quint16 port = quint16(lender.server.port());
        QTcpSocket guess;
        guess.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(guess.waitForConnected(3000));
        EngineCipher cipher = EngineCipher::client();
        guess.write(cipher.greeting());
        QTRY_VERIFY_WITH_TIMEOUT(guess.bytesAvailable() >= 88, 3000);
        QByteArray plain;
        QByteArray header;
        QVERIFY(cipher.feed(guess.readAll(), &plain, &header));
        guess.write(header + cipher.seal(R"({"hex_engine":1,"op":"pair","user":"andres","password":"no-es-esta-1"})" "\n"));
        const QByteArray filler(256 * 1024, 'x');
        for (int i = 0; i < 16 && guess.state() == QAbstractSocket::ConnectedState; ++i) {
            guess.write(cipher.seal(filler));
            guess.flush();
            QTest::qWait(10);
            QCOMPARE(lender.server.heldForTests(), 0);
        }
        // Muchas conexiones de una dirección: las de más se cierran solas.
        std::vector<std::unique_ptr<QTcpSocket>> many;
        for (int i = 0; i < 40; ++i) {
            many.push_back(std::make_unique<QTcpSocket>());
            many.back()->connectToHost(QHostAddress::LocalHost, port);
            QVERIFY(many.back()->waitForConnected(3000));
        }
        QTest::qWait(300);
        QVERIFY2(lender.server.linksForTests() <= 8, qPrintable(QString::number(lender.server.linksForTests())));
    }
};

QTEST_GUILESS_MAIN(EngineServerTest)
#include "test_engine_server.moc"
