// Los límites del acceso desde el móvil: a qué permiso se contesta, cuánto se
// le lee a quien no se ha identificado, cuántas conexiones abre una dirección
// y cuánto se puede probar una contraseña.
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include "chat_session_fixture.hpp"
#include "hexcore/disk_change_tools.hpp"
#include "hexcore/remote/http_message.hpp"
#include "hexcore/remote/remote_account.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "remote_peer.hpp"

using namespace hexcore;

namespace {

QByteArray permissionBody(const QVariant& serial, bool allow) {
    QJsonObject body{{"tool", "empty_bin"}, {"allow", allow}};
    if (serial.isValid())
        body.insert("serial", QJsonValue::fromVariant(serial));
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

}

class RemoteLimitsTest : public QObject {
    Q_OBJECT
private slots:
    // El «Permitir» del móvil dice a qué pregunta contesta. Uno que llega
    // tarde, con la pregunta ya contestada y otra de la misma herramienta en
    // pantalla, no aprueba la nueva.
    void elPermisoSeContestaPorSuNumero() {
        ChatSession chat;
        auto* tool = qobject_cast<BinEmptier*>(chat.agentTool(QStringLiteral("empty_bin")));
        QVERIFY(tool);
        int emptied = 0;
        tool->setBins([] { return QList<BinEmptier::Bin>{{"C:/", 3LL << 30}}; });
        tool->setEmptier([&](const QString&, QString*) { ++emptied; return true; });
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"disk_explore", "empty_bin"});
        QVERIFY(startReady(chat, withTools(QStringLiteral("[{\"name\":\"empty_recycle_bin\",\"arguments\":{}}]"))));
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();
        const auto answer = [&](const QVariant& serial, bool allow) {
            return std::unique_ptr<Peer>(ask(port, "POST", "/api/permission", key, permissionBody(serial, allow)))->status();
        };
        const auto asks = [&] {
            chat.send(QStringLiteral("hazlo"));
            return QTest::qWaitFor([&] { return !chat.permission().isEmpty(); }, 10000);
        };
        const auto ends = [&] {
            return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000);
        };

        QVERIFY(asks());
        const QVariant first = chat.permission().value("serial");
        QVERIFY(first.toLongLong() > 0);
        // Al móvil le llega con la pregunta.
        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        const QJsonObject shown = lastEvent(events.read("event: snapshot"), "snapshot").value(QLatin1String("permission")).toObject();
        QCOMPARE(shown.value(QLatin1String("serial")).toInteger(), first.toLongLong());
        // Sin número, o con otro, no se contesta nada.
        QCOMPARE(answer({}, true), 409);
        QCOMPARE(answer(first.toLongLong() + 1, true), 409);
        QVERIFY(!chat.permission().isEmpty());
        QCOMPARE(answer(first, false), 200);
        QVERIFY(ends());
        QCOMPARE(emptied, 0);

        // Otra pregunta de la misma herramienta: el número viejo ya no vale.
        QVERIFY(asks());
        const QVariant second = chat.permission().value("serial");
        QVERIFY(second.toLongLong() != first.toLongLong());
        QCOMPARE(answer(first, true), 409);
        QVERIFY(!chat.permission().isEmpty());
        QCOMPARE(emptied, 0);
        QCOMPARE(answer(second, true), 200);
        QVERIFY(ends());
        QCOMPARE(emptied, 1);
    }

    // El tope de cuerpo se decide con las cabeceras: quien lo pone las ve antes
    // de que se guarde nada del cuerpo.
    void elTopeDeCuerpoSeDecideConLasCabeceras() {
        const QByteArray head = "POST /api/send HTTP/1.1\r\nHost: h\r\nAuthorization: Bearer k\r\nContent-Length: 50\r\n\r\n";
        QByteArray buffer = head + QByteArray(10, 'x');
        HttpRequest request;
        QByteArray seen;
        const auto byKey = [&seen](const HttpRequest& r) {
            seen = r.path.toUtf8() + ' ' + r.header("Authorization");
            return r.header("authorization") == "Bearer k" ? qsizetype(100) : qsizetype(20);
        };
        QCOMPARE(parseHttpRequest(buffer, &request, byKey), HttpParse::NeedMore);
        QCOMPARE(seen, QByteArray("/api/send Bearer k"));
        buffer = QByteArray(head).replace("Bearer k", "Bearer z") + QByteArray(10, 'x');
        QCOMPARE(parseHttpRequest(buffer, &request, byKey), HttpParse::TooLarge);
    }

    // Sin la clave de un aparato emparejado no se lee un cuerpo grande: se
    // rechaza al ver las cabeceras. Con ella, sí.
    void sinClaveNoSeLeeUnCuerpoGrande() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();

        // Solo las cabeceras, anunciando 30 MB: no hace falta mandar el cuerpo.
        Peer greedy(port);
        QVERIFY(greedy.sendRaw("POST /api/pair HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 31457280\r\n\r\n"));
        greedy.read();
        QCOMPARE(greedy.status(), 413);
        QVERIFY(greedy.closed());
        // Con una clave que no es de nadie, igual.
        Peer liar(port);
        QVERIFY(liar.sendRaw("POST /api/send HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer inventada\r\n"
                             "Content-Length: 31457280\r\n\r\n"));
        liar.read();
        QCOMPARE(liar.status(), 413);
        // Lo que ocupa pedir entrar sí cabe…
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/pair", {}, R"({"name":"iPhone"})"))->status(), 200);
        // …y un aparato emparejado sigue mandando cuerpos grandes (aquí, uno que no es una foto).
        const QByteArray big = "{\"text\":\"hola\",\"images\":[\"" + QByteArray(200 * 1024, 'A') + "\"]}";
        std::unique_ptr<Peer> paired(ask(port, "POST", "/api/send", key, big));
        QCOMPARE(paired->status(), 400);
        QCOMPARE(paired->json().value(QLatin1String("error")).toString(), QStringLiteral("image"));
    }

    // Una dirección no abre conexiones sin fin: pasado el tope, la siguiente se
    // corta; al soltar una, vuelve a haber sitio.
    void unaDireccionNoAbreConexionesSinFin() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        // Dieciséis que no piden nada (una petición a medias).
        std::vector<std::unique_ptr<Peer>> idle;
        for (int i = 0; i < 16; ++i) {
            idle.push_back(std::make_unique<Peer>(port));
            QVERIFY(idle.back()->sendRaw("GET /api/account HTTP/1.1\r\n"));
        }
        QTest::qWait(200);
        for (const auto& peer : idle)
            QVERIFY((peer->drain(), !peer->closed()));
        Peer extra(port);
        extra.sendRaw("GET /api/account HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
        QTRY_VERIFY_WITH_TIMEOUT((extra.drain(), extra.closed()), 3000);
        QCOMPARE(extra.status(), 0);
        // Se va una: la siguiente entra.
        idle.pop_back();
        QTest::qWait(200);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/account"))->status(), 200);
    }

    // La contraseña nueva, de diez caracteres como poco.
    void laContrasenaNuevaPideDiezCaracteres() {
        QCOMPARE(RemoteAccount::problem(QStringLiteral("andres"), QStringLiteral("secreta12")), QStringLiteral("password"));
        QCOMPARE(RemoteAccount::problem(QStringLiteral("andres"), QStringLiteral("secreta123")), QString());
    }

    // Cambiando de dirección en cada intento no se esquiva la espera: tras
    // muchos fallos entre todas, esperan todas (también la que no falló nunca).
    void muchasDireccionesTambienEsperan() {
        RemoteAccount account;
        account.setIterationsForTests(1000);
        QVERIFY(account.create(QStringLiteral("andres"), QStringLiteral("secreta-123")));
        for (int i = 0; i < 20; ++i)
            QCOMPARE(account.check(QStringLiteral("andres"), QStringLiteral("mala"), QStringLiteral("fe80::%1").arg(i)),
                     RemoteAccount::Result::Wrong);
        int seconds = 0;
        QCOMPARE(account.check(QStringLiteral("andres"), QStringLiteral("secreta-123"), QStringLiteral("192.168.1.7"), &seconds),
                 RemoteAccount::Result::Wait);
        QVERIFY(seconds > 0);
        // Cambiar la contraseña (desde la ventana) lo deja a cero.
        QVERIFY(account.change(QStringLiteral("andres"), QStringLiteral("otra-clave-9")));
        QCOMPARE(account.check(QStringLiteral("andres"), QStringLiteral("otra-clave-9"), QStringLiteral("192.168.1.7")),
                 RemoteAccount::Result::Ok);
    }

    // La comprobación que usan los servidores no para el hilo de la ventana:
    // contesta después, en él; y con demasiadas esperando turno, las demás
    // reciben «espera» sin gastar una derivación.
    void laContrasenaSeCompruebaFueraDelHilo() {
        RemoteAccount account;
        account.setIterationsForTests(1000);
        QVERIFY(account.create(QStringLiteral("andres"), QStringLiteral("secreta-123")));
        QList<RemoteAccount::Result> results;
        QThread* answeredIn = nullptr;
        account.checkAsync(QStringLiteral("andres"), QStringLiteral("secreta-123"), QStringLiteral("a"), this,
                           [&](RemoteAccount::Result result, int) {
            results.append(result);
            answeredIn = QThread::currentThread();
        });
        QVERIFY(results.isEmpty());   // aún no: llega con el bucle de eventos
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 1, 5000);
        QCOMPARE(results.first(), RemoteAccount::Result::Ok);
        QCOMPARE(answeredIn, QThread::currentThread());

        // Quien preguntó ya no está: no se le contesta (ni se rompe nada).
        auto* gone = new QObject;
        bool answered = false;
        account.checkAsync(QStringLiteral("andres"), QStringLiteral("mala"), QStringLiteral("a"), gone,
                           [&](RemoteAccount::Result, int) { answered = true; });
        delete gone;
        QTest::qWait(300);
        QVERIFY(!answered);

        // Una ráfaga: las que no caben en la cola esperan.
        results.clear();
        QList<int> waits;
        for (int i = 0; i < 12; ++i)
            account.checkAsync(QStringLiteral("andres"), QStringLiteral("secreta-123"), QStringLiteral("b%1").arg(i), this,
                               [&](RemoteAccount::Result result, int seconds) {
                results.append(result);
                if (result == RemoteAccount::Result::Wait)
                    waits.append(seconds);
            });
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 12, 10000);
        QCOMPARE(results.count(RemoteAccount::Result::Ok), 8);
        QCOMPARE(results.count(RemoteAccount::Result::Wait), 4);
        for (int seconds : waits)
            QVERIFY(seconds > 0);
    }

    // Un mensaje que espera a que el motor despierte: el móvil lo sabe
    // (`waiting`, para enseñar Parar) y lo puede parar.
    void elMovilParaUnMensajeQueEsperaAlMotor() {
        ChatSession chat;
        // Un motor que tarda en cargar: da tiempo a que el aviso llegue al móvil.
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--slow-start", "600"}));
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();
        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        const QJsonObject first = lastEvent(events.read("event: snapshot"), "snapshot");
        QCOMPARE(first.value(QLatin1String("waiting")), QJsonValue(false));
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);

        chat.send(QStringLiteral("uno"));
        QVERIFY(chat.waiting());
        const QJsonObject during = lastEvent(events.read("\"waiting\":true"), "state");
        QCOMPARE(during.value(QLatin1String("waiting")), QJsonValue(true));
        QCOMPARE(during.value(QLatin1String("state")).toString(), QStringLiteral("loading"));
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/stop", key))->status(), 200);
        QVERIFY(!chat.waiting());
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(lastEvent(events.drain(), "state").value(QLatin1String("waiting")) == QJsonValue(false), 3000);
    }

    // Entrar o crear la cuenta lo pide la página de este Hex, en JSON. Un
    // formulario de otra web abierta en casa no crea la cuenta.
    void otraWebNoCreaLaCuenta() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        RemoteAccount account;
        account.setIterationsForTests(1000);
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setAccount(&account);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray host = "127.0.0.1:" + QByteArray::number(port);
        const QByteArray body = R"({"name":"x","user":"andres","password":"secreta-123","create":true})";
        const auto pair = [&](const QByteArray& type, const QByteArray& origin) {
            auto peer = std::make_unique<Peer>(port);
            QByteArray head = "POST /api/pair HTTP/1.1\r\nHost: " + host + "\r\nContent-Type: " + type + "\r\n";
            if (!origin.isEmpty())
                head += "Origin: " + origin + "\r\n";
            peer->sendRaw(head + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            peer->read();
            return peer;
        };
        // Lo que puede mandar un formulario desde otra página.
        QCOMPARE(pair("text/plain", "http://mala.example")->status(), 415);
        QCOMPARE(pair("application/x-www-form-urlencoded", {})->status(), 415);
        // JSON desde otra página (aunque el navegador ya lo pararía antes).
        const auto foreign = pair("application/json", "http://mala.example");
        QCOMPARE(foreign->status(), 403);
        QCOMPARE(foreign->json().value(QLatin1String("error")).toString(), QStringLiteral("origin"));
        QCOMPARE(pair("application/json", "null")->status(), 403);
        QVERIFY(!account.exists());
        // La página propia, y quien no es un navegador.
        QCOMPARE(pair("application/json; charset=utf-8", "http://" + host)->status(), 200);
        QVERIFY(account.exists());
        QByteArray login = body;
        login.replace(",\"create\":true", "");
        std::unique_ptr<Peer> plain(ask(port, "POST", "/api/pair", {}, login));
        QCOMPARE(plain->status(), 200);
    }

    // A un móvil que no lee (suspendido con la conexión abierta) no se le
    // guardan eventos sin fin: se le corta, y otro que sí lee sigue recibiendo.
    void alMovilQueNoLeeSeLeCorta() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setMaxUnsentForTests(256 * 1024);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();
        Peer asleep(port), awake(port);
        QVERIFY(asleep.send("GET", "/api/events", key));
        QVERIFY(asleep.read("event: snapshot").contains("event: snapshot"));
        QVERIFY(awake.send("GET", "/api/events", key));
        QVERIFY(awake.read("event: snapshot").contains("event: snapshot"));
        asleep.stall();
        // Mucho texto, muchas veces: más de lo que cabe en el camino.
        bool cut = false;
        for (int i = 0; i < 400 && !cut; ++i) {
            chat.messages()->setText(1, QString(200 * 1024, QLatin1Char('a' + i % 20)));
            QTest::qWait(60);
            awake.drain();
            cut = server.streamsForTests() == 1;
        }
        QVERIFY(cut);
        QCOMPARE(server.streamsForTests(), 1);
        QVERIFY(!awake.closed());
    }
};

QTEST_MAIN(RemoteLimitsTest)
#include "test_remote_limits.moc"
