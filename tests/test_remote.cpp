// Acceso desde el móvil: HTTP mínimo, emparejamiento, red local y el servidor
// de punta a punta sobre una ChatSession con el motor de mentira.
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>

#include "canned_web.hpp"
#include "chat_session_fixture.hpp"
#include "hexcore/remote/http_message.hpp"
#include "hexcore/remote/remote_account.hpp"
#include "hexcore/remote/remote_devices.hpp"
#include "hexcore/remote/remote_network.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "remote_peer.hpp"
#include "watcher_fixture.hpp"

using namespace hexcore;

class RemoteTest : public QObject {
    Q_OBJECT
private slots:
    void leePeticionesHttp() {
        QByteArray buffer = "POST /api/open?x=1&y=a%20b HTTP/1.1\r\nHost: 10.0.0.2:47860\r\n"
                            "Content-Length: 5\r\n\r\nhel";
        HttpRequest r;
        QCOMPARE(parseHttpRequest(buffer, &r, 100), HttpParse::NeedMore);
        buffer += "lo";
        QCOMPARE(parseHttpRequest(buffer, &r, 100), HttpParse::Done);
        QCOMPARE(r.method, QByteArray("POST"));
        QCOMPARE(r.path, QStringLiteral("/api/open"));
        QCOMPARE(r.query.queryItemValue(QStringLiteral("y")), QStringLiteral("a b"));
        QCOMPARE(r.header("HOST"), QByteArray("10.0.0.2:47860"));
        QCOMPARE(r.body, QByteArray("hello"));
        QVERIFY(buffer.isEmpty());

        QByteArray big = "POST / HTTP/1.1\r\nContent-Length: 101\r\n\r\n";
        QCOMPARE(parseHttpRequest(big, &r, 100), HttpParse::TooLarge);
        QByteArray chunked = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
        QCOMPARE(parseHttpRequest(chunked, &r, 100), HttpParse::Bad);
        QByteArray nonsense = "hola\r\n\r\n";
        QCOMPARE(parseHttpRequest(nonsense, &r, 100), HttpParse::Bad);
        QByteArray endless(20000, 'a');
        QCOMPARE(parseHttpRequest(endless, &r, 100), HttpParse::TooLarge);

        const QByteArray out = httpResponse(404, "text/plain", "no");
        QVERIFY(out.startsWith("HTTP/1.1 404 Not Found\r\n"));
        QVERIFY(out.contains("Content-Length: 2\r\n"));
        QVERIFY(out.contains("Cache-Control: no-store"));
        QVERIFY(out.endsWith("\r\n\r\nno"));
        QCOMPARE(httpEvent("state", "{\"a\":1}"), QByteArray("event: state\ndata: {\"a\":1}\n\n"));
    }

    void soloLaRedDeCasa() {
        QVERIFY(isLanPeer(QHostAddress(QStringLiteral("192.168.1.20"))));
        QVERIFY(isLanPeer(QHostAddress(QStringLiteral("10.1.2.3"))));
        QVERIFY(isLanPeer(QHostAddress(QStringLiteral("172.20.0.5"))));
        QVERIFY(isLanPeer(QHostAddress(QStringLiteral("127.0.0.1"))));
        QVERIFY(isLanPeer(QHostAddress(QStringLiteral("::ffff:192.168.0.7"))));
        QVERIFY(isLanPeer(QHostAddress(QStringLiteral("fe80::1"))));
        QVERIFY(!isLanPeer(QHostAddress(QStringLiteral("100.101.102.103"))));   // Tailscale
        // Las de Tailscale son de su propio interruptor: 100.64/10 y su IPv6.
        QVERIFY(isTailscalePeer(QHostAddress(QStringLiteral("100.101.102.103"))));
        QVERIFY(isTailscalePeer(QHostAddress(QStringLiteral("100.64.0.1"))));
        QVERIFY(isTailscalePeer(QHostAddress(QStringLiteral("100.127.255.254"))));
        QVERIFY(isTailscalePeer(QHostAddress(QStringLiteral("::ffff:100.93.1.2"))));
        QVERIFY(isTailscalePeer(QHostAddress(QStringLiteral("fd7a:115c:a1e0::1"))));
        QVERIFY(!isTailscalePeer(QHostAddress(QStringLiteral("100.63.255.255"))));
        QVERIFY(!isTailscalePeer(QHostAddress(QStringLiteral("100.128.0.1"))));
        QVERIFY(!isTailscalePeer(QHostAddress(QStringLiteral("192.168.1.20"))));
        QVERIFY(!isTailscalePeer(QHostAddress(QStringLiteral("127.0.0.1"))));
        QVERIFY(!isTailscalePeer(QHostAddress(QStringLiteral("fd7a:115c:a1e1::1"))));
        for (const QString& address : tailscaleAddresses())
            QVERIFY(isTailscalePeer(QHostAddress(address)));
        QVERIFY(!isLanPeer(QHostAddress(QStringLiteral("172.32.0.1"))));
        QVERIFY(!isLanPeer(QHostAddress(QStringLiteral("8.8.8.8"))));
        QVERIFY(!isLanPeer(QHostAddress(QStringLiteral("2001:4860::8888"))));

        QVERIFY(isAddressHost("192.168.1.20:47860"));
        QVERIFY(isAddressHost("[fe80::1]:47860"));
        QVERIFY(isAddressHost("10.0.0.1"));
        QVERIFY(!isAddressHost("evil.example:47860"));
        QVERIFY(!isAddressHost(""));

        const QrImage qr = makeQr(QStringLiteral("http://192.168.1.20:47860/#pair=abcdefghijklmnop"));
        QVERIFY(qr.size >= 21);
        QVERIFY(qr.path.startsWith(QLatin1Char('M')));
    }

    void emparejaUnaVezYGuardaSoloLaHuella() {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("remote-devices.json"));
        RemoteDevices devices;
        devices.open(file);
        QString why;
        QVERIFY(devices.pair(QStringLiteral("x"), QStringLiteral("Pixel"), &why).isEmpty());
        QCOMPARE(why, QStringLiteral("expired"));

        const QString code = devices.newPairingCode();
        QVERIFY(devices.pair(QStringLiteral("mala"), QStringLiteral("Pixel"), &why).isEmpty());
        QCOMPARE(why, QStringLiteral("wrong"));
        const QString key = devices.pair(code, QStringLiteral("  Pixel 8  "));
        QVERIFY(!key.isEmpty());
        // De un solo uso.
        QVERIFY(devices.pair(code, QStringLiteral("Otro")).isEmpty());
        QCOMPARE(devices.devices().size(), 1);
        QCOMPARE(devices.devices().first().name, QStringLiteral("Pixel 8"));
        const QString id = devices.check(key);
        QCOMPARE(id, devices.devices().first().id);
        QVERIFY(devices.check(QStringLiteral("otra")).isEmpty());

        // En el fichero no está la clave, solo su huella; y se vuelve a leer.
        QFile saved(file);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(!saved.readAll().contains(key.toUtf8()));
        RemoteDevices again;
        again.open(file);
        QCOMPARE(again.check(key), id);

        QSignalSpy removed(&again, &RemoteDevices::removed);
        QVERIFY(again.remove(id));
        QCOMPARE(removed.count(), 1);
        QVERIFY(again.check(key).isEmpty());
    }

    void variosIntentosMalosRetiranElCodigo() {
        RemoteDevices devices;
        const QString code = devices.newPairingCode();
        for (int i = 0; i < 5; ++i)
            devices.pair(QStringLiteral("mala"), QStringLiteral("x"));
        QVERIFY(devices.pairingCode().isEmpty());
        QVERIFY(devices.pair(code, QStringLiteral("x")).isEmpty());
        // Y caduca.
        devices.newPairingCode(-1);
        QVERIFY(devices.pairingCode().isEmpty());
    }

    // Cada forma de llegar con su interruptor: con solo Tailscale encendido se
    // escucha, pero a quien llega por la red de casa (aquí, este equipo) no se
    // le atiende; al encender la red local, sí, y al apagarla se le corta.
    void cadaFormaDeLlegarTieneSuInterruptor() {
        ChatSession chat;
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setTailscaleEnabled(true);
        QVERIFY(server.listening());
        QVERIFY(server.tailscaleEnabled());
        QVERIFY(!server.lanEnabled());
        // La dirección y el QR de la red local no se dan con ella apagada.
        QVERIFY(server.baseUrl().isEmpty());
        QVERIFY(server.qrPath().isEmpty());
        // Los de Tailscale, si este equipo está en Tailscale.
        QCOMPARE(server.tailscaleUrl().isEmpty(), server.tailscaleAddress().isEmpty());
        QCOMPARE(server.tailscaleQrPath().isEmpty(), server.tailscaleAddress().isEmpty());
        if (!server.tailscaleAddress().isEmpty())
            QCOMPARE(server.tailscaleUrl(), QStringLiteral("http://%1:%2/").arg(server.tailscaleAddress()).arg(server.port()));
        const int port = server.port();
        {
            Peer local(port);
            local.send("GET", "/");
            QVERIFY(!local.read({}, 1500).startsWith("HTTP/1.1 200"));
        }
        server.setLanEnabled(true);
        QCOMPARE(server.port(), port);   // sigue siendo el mismo servidor
        const QString key = server.pairedDevices().join(QStringLiteral("Móvil"));
        Peer page(port);
        QVERIFY(page.send("GET", "/"));
        QVERIFY(page.read().startsWith("HTTP/1.1 200"));
        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key.toLatin1()));
        QVERIFY(events.read("event: snapshot").contains("event: snapshot"));
        // Apagar la red local corta a quien entró por ella; Tailscale sigue.
        server.setLanEnabled(false);
        QVERIFY(server.listening());
        QTRY_VERIFY_WITH_TIMEOUT((events.drain(), events.closed()), 3000);
        server.setTailscaleEnabled(false);
        QVERIFY(!server.listening());
    }

    void apagadoNoEscucha() {
        ChatSession chat;
        RemoteServer server(&chat, nullptr);
        QVERIFY(!server.listening());
        server.setPreferredPort(0);
        server.setLanEnabled(true);
        QVERIFY(server.listening());
        QVERIFY(server.port() > 0);
        server.setLanEnabled(false);
        QVERIFY(!server.listening());
    }

    void deMovilAPCYAlReves() {
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        RemoteServer server(&chat, &store);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();

        // La página se sirve a cualquiera; la API, no.
        std::unique_ptr<Peer> page(ask(port, "GET", "/"));
        QCOMPARE(page->status(), 200);
        QVERIFY(page->read().contains("Content-Security-Policy"));
        QVERIFY(page->read().contains("<title>Hex</title>"));
        // La página trae sus estilos y sus scripts de Hex, sin nada en línea.
        QVERIFY(page->read().contains("script-src 'self'"));
        for (const QByteArray part : {"/phone.css", "/phone.js", "/phone-markdown.js", "/phone-code.js", "/phone-conversations.js", "/phone-text.js", "/phone-agent.js", "/phone-messages.js", "/phone-steps.js", "/phone-cards.js", "/phone-desk.js"}) {
            QVERIFY(page->read().contains(part));
            std::unique_ptr<Peer> piece(ask(port, "GET", part));
            QCOMPARE(piece->status(), 200);
            QVERIFY(piece->read().size() > 500);
        }
        std::unique_ptr<Peer> denied(ask(port, "GET", "/api/events"));
        QCOMPARE(denied->status(), 401);
        // Por nombre, no: solo por la dirección.
        std::unique_ptr<Peer> named(ask(port, "GET", "/", {}, {}, "hex.example:47860"));
        QCOMPARE(named->status(), 403);

        // Sin código: la página se da de alta sola y recibe su clave. La app
        // de la pantalla de inicio, igual, como otro aparato.
        std::unique_ptr<Peer> paired(ask(port, "POST", "/api/pair", {}, R"({"name":"Pixel"})"));
        QCOMPARE(paired->status(), 200);
        const QByteArray key = paired->json().value(QLatin1String("key")).toString().toUtf8();
        QVERIFY(!key.isEmpty());
        QCOMPARE(server.devices().size(), 1);
        std::unique_ptr<Peer> app(ask(port, "POST", "/api/pair", {}, R"({"name":"Pixel app"})"));
        QCOMPARE(app->status(), 200);
        QCOMPARE(server.devices().size(), 2);
        server.removeDevice(server.pairedDevices().devices().last().id);
        QCOMPARE(server.devices().size(), 1);

        // Los eventos empiezan con todo lo que hay.
        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        QVERIFY(events.read("event: snapshot").contains("text/event-stream"));
        QTRY_VERIFY(events.read("\n\n", 100).contains("\"state\":\"ready\""));
        QVERIFY(server.devices().first().toMap().value(QStringLiteral("online")).toBool());

        // Lo que manda el móvil sale en el PC, y la respuesta llega al móvil.
        std::unique_ptr<Peer> sent(ask(port, "POST", "/api/send", key, R"({"text":"hola desde el movil"})"));
        QCOMPARE(sent->status(), 200);
        QCOMPARE(textAt(chat, 0), QStringLiteral("hola desde el movil"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(events.read("eco: hola desde el movil", 200).contains("eco: hola desde el movil"), 5000);
        QCOMPARE(lastEvent(events.drain(), "message").value(QLatin1String("index")).toInt(), 1);
        // Con el modelo escribiendo sin parar (un cambio cada 20 ms), lo
        // escrito llega mientras escribe, no al acabar.
        {
            MessageModel* model = chat.messages();
            events.drain();
            QElapsedTimer clock;
            clock.start();
            bool arrived = false;
            while (clock.elapsed() < 600 && !arrived) {
                emit model->dataChanged(model->index(1), model->index(1));
                QTest::qWait(20);
                arrived = events.read("event: message", 1).contains("event: message");
            }
            QVERIFY(arrived);
            QVERIFY(clock.elapsed() < 300);
        }

        // Y lo que se hace en el PC llega al móvil: conversación nueva.
        chat.newConversation();
        QTRY_VERIFY_WITH_TIMEOUT(events.read("event: messages", 200).contains("event: messages"), 3000);
        QVERIFY(lastEvent(events.drain(), "messages").value(QLatin1String("messages")).toArray().isEmpty());
        // La conversación guardada se puede abrir desde el móvil.
        QTRY_VERIFY(!lastEvent(events.read("event: conversations", 200), "conversations")
                         .value(QLatin1String("list")).toArray().isEmpty());
        const qint64 id = store.conversations().first().id;
        std::unique_ptr<Peer> opened(ask(port, "POST", "/api/open", key, QByteArray(R"({"id":)") + QByteArray::number(id) + "}"));
        QCOMPARE(opened->json().value(QLatin1String("ok")).toBool(), true);
        QCOMPARE(chat.currentConversation(), id);
        QCOMPARE(chat.messages()->rowCount(), 2);

        // Quitar el aparato le corta los eventos y le retira la clave.
        server.removeDevice(server.devices().first().toMap().value(QStringLiteral("id")).toString());
        QTRY_VERIFY((events.drain(), events.closed()));
        std::unique_ptr<Peer> gone(ask(port, "POST", "/api/new", key));
        QCOMPARE(gone->status(), 401);
    }

    // Para mirar la página del móvil en un navegador sin Hex ni modelo: con
    // HEXCORE_REMOTE_DEMO=<segundos> deja un servidor en 127.0.0.1:47999 sobre el
    // motor de mentira, con un aparato emparejado cuya clave se escribe en
    // `hex-remote-demo-key.txt` de la carpeta temporal (se pone en
    // `localStorage.hexKey` de la página).
    void paginaParaMirar() {
        const int seconds = qEnvironmentVariableIntValue("HEXCORE_REMOTE_DEMO");
        if (seconds <= 0)
            QSKIP("solo con HEXCORE_REMOTE_DEMO");
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        for (const QString& title : {QStringLiteral("Receta de gazpacho"), QStringLiteral("Un viaje a Lisboa con los niños en abril")})
            store.createConversation(title, QStringLiteral("fake"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        RemoteServer server(&chat, &store);
        server.setPreferredPort(47999);
        server.setLanEnabled(true);
        // Con HEXCORE_REMOTE_DEMO_ACCOUNT=1, sin cuenta: la página pide crearla.
        RemoteAccount account;
        if (qEnvironmentVariableIntValue("HEXCORE_REMOTE_DEMO_ACCOUNT") == 1)
            server.setAccount(&account);
        // Unos ajustes de mentira, para ver la hoja de Ajustes.
        QJsonObject options{{"web", true}, {"webAvailable", true}, {"theme", "graphite"}, {"accent", "mint"},
                            {"chatModel", "gemma.hnf"}, {"imageModel", ""},
                            {"textModels", QJsonArray{QJsonObject{{"file", "gemma.hnf"}, {"label", "Gemma 4 12B"}},
                                                      QJsonObject{{"file", "qwen.hnf"}, {"label", "Qwen 3.5 9B"}}}},
                            {"imageModels", QJsonArray{QJsonObject{{"file", "flux.hnf"}, {"label", "FLUX.2 klein"}}}}};
        server.setOptions([&options] { return options; }, [&options, &chat](const QString& k, const QJsonValue& v) {
            if (k == QLatin1String("thinking"))
                chat.setThinkingLevel(v.toInt());
            else
                options.insert(k, v);
            return true;
        });
        // Unos observadores, para ver su hoja: dos vigilando y uno que falla.
        Watchers watchers;
        watchers.open({});
        watchers.create(wanted("La web de la tienda", watching("código 200"), "always"), nullptr);
        watchers.create(wanted("Quién llena la caché", watching("nada nuevo"), "for", 90), nullptr);
        watchers.create(wanted("La copia de seguridad", ending("sin red", 2)), nullptr);
        server.setWatchers(&watchers);
        const QString key = server.pairedDevices().join(QStringLiteral("demo"));
        QFile keyFile(QDir::temp().filePath(QStringLiteral("hex-remote-demo-key.txt")));
        QVERIFY(keyFile.open(QIODevice::WriteOnly));
        keyFile.write(key.toUtf8());
        keyFile.close();
        chat.send(QStringLiteral("Hola, ¿qué tal?"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTest::qWait(seconds * 1000);
    }

    void fotosDelMovil() {
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        RemoteServer server(&chat, &store);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QString key = server.pairedDevices().join(QStringLiteral("x"));

        QImage image(4, 4, QImage::Format_RGB888);
        image.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        const QByteArray body = QJsonDocument(QJsonObject{{"text", "mira"}, {"images", QJsonArray{QString::fromLatin1(png.toBase64())}}})
                                    .toJson(QJsonDocument::Compact);
        std::unique_ptr<Peer> sent(ask(port, "POST", "/api/send", key.toUtf8(), body));
        QCOMPARE(sent->status(), 200);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->index(0).data(MessageModel::ImagesRole).toStringList().size(), 1);
        // Se puede ver desde el móvil, por su posición en la conversación.
        std::unique_ptr<Peer> picture(ask(port, "GET", "/api/image?row=0&i=0", key.toUtf8()));
        QCOMPARE(picture->status(), 200);
        QVERIFY(picture->read().contains("Content-Type: image/"));
        std::unique_ptr<Peer> none(ask(port, "GET", "/api/image?row=1&i=0", key.toUtf8()));
        QCOMPARE(none->status(), 404);

        // Un fichero de texto va con el mensaje, con su nombre (sin la ruta
        // que traiga) y su texto para el modelo.
        const auto withFile = [&](const QString& name, const QByteArray& bytes) {
            const QJsonObject file{{"name", name}, {"data", QString::fromLatin1(bytes.toBase64())}};
            const QByteArray body = QJsonDocument(QJsonObject{{"text", "lee esto"}, {"documents", QJsonArray{file}}})
                                        .toJson(QJsonDocument::Compact);
            return std::unique_ptr<Peer>(ask(port, "POST", "/api/send", key.toUtf8(), body));
        };
        const int before = chat.messages()->rowCount();
        QCOMPARE(withFile(QStringLiteral("../../notas de la obra.txt"), "El hormigon llega el martes.")->status(), 200);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QVariantList shown = chat.messages()->index(before).data(MessageModel::DocumentsRole).toList();
        QCOMPARE(shown.size(), 1);
        QVERIFY2(shown.first().toMap().value("name").toString() == QStringLiteral("notas de la obra.txt") ||
                     shown.first().toString() == QStringLiteral("notas de la obra.txt"),
                 qPrintable(QVariant(shown).toString()));
        QVERIFY(chat.messages()->index(before + 1).data(MessageModel::TextRole).toString().contains("El hormigon llega el martes."));
        // Uno que no se sabe leer no manda nada, y se dice cuál.
        const int rows = chat.messages()->rowCount();
        std::unique_ptr<Peer> unread = withFile(QStringLiteral("foto.bin"), QByteArray("\x00\x01\x02\xff\xfe\x00\x00\x03", 8).repeated(50));
        QCOMPARE(unread->status(), 400);
        QVERIFY(unread->read().contains("\"error\":\"document\"") && unread->read().contains("foto.bin"));
        QCOMPARE(chat.messages()->rowCount(), rows);

        // Un documento creado por el modelo se baja desde el móvil; un archivo
        // de la red no pasa por Hex: el móvil recibe su dirección.
        chat.messages()->setFiles(1, {QVariantMap{{"name", "nota.md"}, {"url", "document:abc123"}, {"document", true},
                                                  {"format", "md"}, {"title", "Nota"}, {"content", "hola **mundo**"}},
                                      QVariantMap{{"name", "manual.pdf"}, {"url", "https://example.org/manual.pdf"}}});
        std::unique_ptr<Peer> note(ask(port, "GET", "/api/file?row=1&i=0", key.toUtf8()));
        QCOMPARE(note->status(), 200);
        const QByteArray asFile = "attachment; filename*=UTF-8\x27\x27nota.md";
        QVERIFY(note->read().contains(asFile));
        QVERIFY(note->read().contains("mundo"));
        // Un texto lleva su codificación: sin ella el móvil leía «maÃ±ana».
        QVERIFY2(note->read().contains("; charset=utf-8\r\n"), note->read().left(300).constData());
        // Uno grande sale a trozos y llega entero.
        const QString big = QString(3 * 1024 * 1024, QLatin1Char('a')) + QStringLiteral("FIN");
        chat.messages()->setFiles(1, {QVariantMap{{"name", "grande.md"}, {"url", "document:def456"}, {"document", true},
                                                  {"format", "md"}, {"title", "Grande"}, {"content", big}},
                                      QVariantMap{{"name", "manual.pdf"}, {"url", "https://example.org/manual.pdf"}}});
        std::unique_ptr<Peer> large(ask(port, "GET", "/api/file?row=1&i=0", key.toUtf8()));
        QCOMPARE(large->status(), 200);
        const QByteArray got = large->read({}, 15000);
        const qsizetype bodyAt = got.indexOf("\r\n\r\n") + 4;
        const qsizetype lengthAt = got.indexOf("Content-Length: ") + 16;
        QVERIFY(got.size() - bodyAt > 3 * 1024 * 1024);
        QCOMPARE(got.mid(lengthAt, got.indexOf('\r', lengthAt) - lengthAt).toLongLong(), qint64(got.size() - bodyAt));
        QVERIFY(got.trimmed().endsWith("FIN"));
        chat.messages()->setFiles(1, {QVariantMap{{"name", "nota.md"}, {"url", "document:abc123"}, {"document", true},
                                                  {"format", "md"}, {"title", "Nota"}, {"content", "hola **mundo**"}},
                                      QVariantMap{{"name", "manual.pdf"}, {"url", "https://example.org/manual.pdf"}}});
        // El de la red lo baja este equipo y se lo pasa; si no puede, lo dice.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/file?row=1&i=1", key.toUtf8()))->status(), 502);
        CannedWeb web;
        web.downloadError = QStringLiteral("no se pudo");
        chat.setWeb(&web);
        std::unique_ptr<Peer> failedFile(ask(port, "GET", "/api/file?row=1&i=1", key.toUtf8()));
        QCOMPARE(failedFile->status(), 502);
        QCOMPARE(web.downloads.size(), 1);
        QVERIFY(web.downloads.first().startsWith(QStringLiteral("https://example.org/manual.pdf -> ")));
        // Bajado (aquí lo deja la prueba donde lo dejaría la descarga), se entrega.
        const QString landed = web.downloads.first().section(QStringLiteral(" -> "), 1);
        QFile pdf(landed);
        QVERIFY(pdf.open(QIODevice::WriteOnly));
        pdf.write("%PDF-1.4 manual");
        pdf.close();
        std::unique_ptr<Peer> manual(ask(port, "GET", "/api/file?row=1&i=1", key.toUtf8()));
        QCOMPARE(manual->status(), 200);
        QVERIFY(manual->read().contains("%PDF-1.4 manual"));
        QCOMPARE(web.downloads.size(), 1);   // ya estaba: no se baja otra vez
        QFile::remove(landed);
        chat.setWeb(nullptr);
        // Un fichero de este equipo que el modelo enseñó: se entrega desde el
        // disco, por su posición; al móvil no se le cuenta la ruta.
        QTemporaryDir here;
        const QString onPc = here.filePath(QStringLiteral("plano de la casa.pdf"));
        {
            QFile plan(onPc);
            QVERIFY(plan.open(QIODevice::WriteOnly));
            plan.write("%PDF-1.4 plano");
        }
        chat.messages()->setFiles(1, {QVariantMap{{"name", "plano de la casa.pdf"}, {"url", QUrl::fromLocalFile(onPc).toString()},
                                                  {"local", true}, {"path", onPc}, {"size", 14.0}}});
        std::unique_ptr<Peer> plan(ask(port, "GET", "/api/file?row=1&i=0", key.toUtf8()));
        QCOMPARE(plan->status(), 200);
        QVERIFY(plan->read().contains("Content-Type: application/pdf"));
        QVERIFY(plan->read().contains("%PDF-1.4 plano"));
        {
            Peer events(port);
            QVERIFY(events.send("GET", "/api/events", key.toUtf8()));
            const QByteArray snapshot = events.read("\n\n");
            QVERIFY2(snapshot.contains("\"local\":true"), snapshot.left(400).constData());
            QVERIFY(!snapshot.contains(QFileInfo(here.path()).fileName().toUtf8()));   // ni la carpeta
        }
        // Si ya no está, no se entrega nada.
        QFile::remove(onPc);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/file?row=1&i=0", key.toUtf8()))->status(), 404);
        chat.messages()->setFiles(1, {QVariantMap{{"name", "nota.md"}, {"url", "document:abc123"}, {"document", true},
                                                  {"format", "md"}, {"title", "Nota"}, {"content", "hola **mundo**"}},
                                      QVariantMap{{"name", "manual.pdf"}, {"url", "https://example.org/manual.pdf"}}});
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/file?row=1&i=7", key.toUtf8()))->status(), 404);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/file?row=1&i=0"))->status(), 401);
        chat.messages()->setToolsUsed(1, {QVariantMap{{"name", "web_search"}, {"count", 2}, {"failed", 0}, {"ms", 1500}}});
        Peer listed(port);
        QVERIFY(listed.send("GET", "/api/events", key.toUtf8()));
        const QByteArray all = listed.read("\n\n");   // el evento entero
        const QByteArray webFile = "\"url\":\"https://example.org/manual.pdf\"";
        QVERIFY(all.contains(webFile));
        const QByteArray usedTool = "\"name\":\"web_search\"";
        QVERIFY(all.contains(usedTool));
        QVERIFY(!all.contains("document:abc123"));
        QVERIFY(!all.contains("hola **mundo**"));

        // Algo que no es una imagen se rechaza.
        const QByteArray junk = R"({"text":"x","images":["aG9sYQ=="]})";
        std::unique_ptr<Peer> bad(ask(port, "POST", "/api/send", key.toUtf8(), junk));
        QCOMPARE(bad->status(), 400);
    }
    // La cuenta: se guarda sin la contraseña, se comprueba y, tras varios
    // fallos desde una dirección, esa dirección espera.
    void laCuentaGuardaSoloLaDerivacion() {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("remote-account.json"));
        RemoteAccount account;
        account.setIterationsForTests(1000);
        account.open(file);
        QVERIFY(!account.exists());
        QVERIFY(!account.create(QStringLiteral(""), QStringLiteral("secreta-123")));
        QVERIFY(!account.create(QStringLiteral("andres"), QStringLiteral("corta")));
        QVERIFY(account.create(QStringLiteral(" Andres "), QStringLiteral("secreta-123")));
        QVERIFY(!account.create(QStringLiteral("otro"), QStringLiteral("secreta-456")));   // ya hay una
        QCOMPARE(account.user(), QStringLiteral("Andres"));
        QFile saved(file);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(!saved.readAll().contains("secreta-123"));
        saved.close();

        RemoteAccount again;
        again.open(file);
        QVERIFY(again.exists());
        QCOMPARE(again.check(QStringLiteral("andres"), QStringLiteral("secreta-123"), QStringLiteral("a")),
                 RemoteAccount::Result::Ok);
        for (int i = 0; i < 5; ++i)
            QCOMPARE(again.check(QStringLiteral("andres"), QStringLiteral("mala"), QStringLiteral("a")),
                     RemoteAccount::Result::Wrong);
        int seconds = 0;
        QCOMPARE(again.check(QStringLiteral("andres"), QStringLiteral("secreta-123"), QStringLiteral("a"), &seconds),
                 RemoteAccount::Result::Wait);
        QVERIFY(seconds > 0);
        // Otra dirección no espera.
        QCOMPARE(again.check(QStringLiteral("andres"), QStringLiteral("secreta-123"), QStringLiteral("b")),
                 RemoteAccount::Result::Ok);

        QSignalSpy replaced(&again, &RemoteAccount::replaced);
        again.reset();
        QVERIFY(!again.exists());
        QVERIFY(!QFile::exists(file));
        QCOMPARE(replaced.count(), 1);
    }

    // Por HTTP: sin cuenta, la página la crea; con ella, se entra con usuario
    // y contraseña; cambiarla echa a todos.
    void seEntraConLaCuenta() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        RemoteAccount account;
        account.setIterationsForTests(1000);
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        // Lo que entró antes de haber cuenta ya no vale.
        const QString old = server.pairedDevices().join(QStringLiteral("viejo"));
        server.setAccount(&account);
        QVERIFY(server.pairedDevices().devices().isEmpty());
        server.setLanEnabled(true);
        const int port = server.port();

        std::unique_ptr<Peer> status(ask(port, "GET", "/api/account"));
        QCOMPARE(status->status(), 200);
        QCOMPARE(status->json().value(QLatin1String("exists")).toBool(), false);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/events", old.toUtf8()))->status(), 401);
        std::unique_ptr<Peer> noCreate(ask(port, "POST", "/api/pair", {}, R"({"name":"iPhone","user":"a","password":"secreta-123"})"));
        QCOMPARE(noCreate->status(), 403);
        QCOMPARE(noCreate->json().value(QLatin1String("error")).toString(), QStringLiteral("setup"));
        std::unique_ptr<Peer> shortPw(ask(port, "POST", "/api/pair", {}, R"({"name":"iPhone","user":"a","password":"x","create":true})"));
        QCOMPARE(shortPw->status(), 400);
        QCOMPARE(shortPw->json().value(QLatin1String("error")).toString(), QStringLiteral("password"));
        std::unique_ptr<Peer> created(ask(port, "POST", "/api/pair", {}, R"({"name":"iPhone","user":"andres","password":"secreta-123","create":true})"));
        QCOMPARE(created->status(), 200);
        QVERIFY(account.exists());
        const QByteArray key = created->json().value(QLatin1String("key")).toString().toUtf8();
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/account"))->json().value(QLatin1String("exists")).toBool(), true);

        // Ya con cuenta: crear otra no se puede, y sin la contraseña no se entra.
        std::unique_ptr<Peer> wrong(ask(port, "POST", "/api/pair", {}, R"({"name":"Pixel","user":"andres","password":"otra-cosa","create":true})"));
        QCOMPARE(wrong->status(), 403);
        QCOMPARE(wrong->json().value(QLatin1String("error")).toString(), QStringLiteral("wrong"));
        std::unique_ptr<Peer> right(ask(port, "POST", "/api/pair", {}, R"({"name":"Pixel","user":"ANDRES","password":"secreta-123"})"));
        QCOMPARE(right->status(), 200);
        QCOMPARE(server.devices().size(), 2);
        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        QVERIFY(events.read("event: snapshot").contains("event: snapshot"));

        // Cambiar la contraseña echa a todos.
        QVERIFY(account.change(QStringLiteral("andres"), QStringLiteral("nueva-12345")));
        QVERIFY(server.devices().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT((events.drain(), events.closed()), 3000);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/events", key))->status(), 401);

        // Muchos intentos malos desde una dirección: a esperar.
        for (int i = 0; i < 5; ++i)
            std::unique_ptr<Peer>(ask(port, "POST", "/api/pair", {}, R"({"name":"x","user":"andres","password":"mala-mala"})"));
        std::unique_ptr<Peer> waiting(ask(port, "POST", "/api/pair", {}, R"({"name":"x","user":"andres","password":"nueva-12345"})"));
        QCOMPARE(waiting->status(), 429);
        QVERIFY(waiting->json().value(QLatin1String("seconds")).toInt() > 0);
    }
    // El modo agente y los ajustes desde el móvil.
    void modoAgenteYAjustesDesdeElMovil() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        int thinking = 0;
        server.setOptions([&thinking] { return QJsonObject{{"theme", "graphite"}, {"thinkingSet", thinking}}; },
                          [&thinking](const QString& key, const QJsonValue& value) {
                              if (key != QLatin1String("thinking"))
                                  return false;
                              thinking = value.toInt();
                              return true;
                          });
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();

        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        const QJsonObject first = lastEvent(events.read("event: snapshot"), "snapshot");
        QCOMPARE(first.value(QLatin1String("mode")).toString(), QStringLiteral("chat"));
        QVERIFY(!first.value(QLatin1String("catalog")).toArray().isEmpty());
        QCOMPARE(first.value(QLatin1String("options")).toObject().value(QLatin1String("theme")).toString(), QStringLiteral("graphite"));
        QVERIFY(first.value(QLatin1String("permission")).toObject().isEmpty());

        // El modo: solo chat o agent.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/mode", key, R"({"mode":"otro"})"))->status(), 400);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/mode", key, R"({"mode":"agent"})"))->status(), 200);
        QCOMPARE(chat.mode(), QStringLiteral("agent"));
        // Las herramientas: solo ids del catálogo.
        const QString topic = first.value(QLatin1String("catalog")).toArray().first().toObject().value(QLatin1String("id")).toString();
        const QByteArray tools = "{\"tools\":[\"" + topic.toUtf8() + "\",\"inventada\"]}";
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/tools", key, tools))->status(), 200);
        QCOMPARE(chat.agentTools(), QStringList{topic});
        // Sin permiso que contestar, no se contesta nada.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/permission", key, R"({"tool":"trash","allow":true})"))->status(), 409);
        // Un ajuste: lo aplica quien monta la aplicación.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/option", key, R"({"key":"thinking","value":2})"))->status(), 200);
        QCOMPARE(thinking, 2);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/option", key, R"({"key":"motor","value":"x"})"))->status(), 400);
        // Y el estado nuevo llega por los eventos.
        const QJsonObject now = lastEvent(events.read("\"thinkingSet\":2"), "state");
        QCOMPARE(now.value(QLatin1String("options")).toObject().value(QLatin1String("thinkingSet")).toInt(), 2);
        QCOMPARE(now.value(QLatin1String("mode")).toString(), QStringLiteral("agent"));
        // Sin clave, nada de esto.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/mode", {}, R"({"mode":"chat"})"))->status(), 401);
    }
};

QTEST_MAIN(RemoteTest)
#include "test_remote.moc"
