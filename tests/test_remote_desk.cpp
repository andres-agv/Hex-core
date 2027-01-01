// La mesa de trabajo del chat desde el móvil (remote_desk.cpp): la lista con
// el estado, leer, subir y deshacer, sobre una ChatSession con el motor de
// mentira.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "chat_session_fixture.hpp"
#include "hexcore/desk.hpp"
#include "hexcore/message_model.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "remote_peer.hpp"

using namespace hexcore;

class RemoteDeskTest : public QObject {
    Q_OBJECT
private slots:
    // La mesa de trabajo desde el móvil: la lista llega con el estado, cada
    // fichero se pide por su posición, y se deshace un cambio por su ficha.
    void laMesaDesdeElMovil() {
        QTemporaryDir dir;
        const QString path = dir.filePath("capitulo-1.md");
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("# Uno\r\n\r\nLlegó.\r\n");   // con CRLF: el móvil lo recibe como lo lee el modelo
        }
        ChatSession chat;
        QVERIFY(chat.desk()->add(path).isEmpty());
        const QString calls = QStringLiteral("[{\"name\":\"desk_edit\",\"arguments\":{\"file\":\"capitulo-1.md\","
                                             "\"old_text\":\"Llegó.\",\"new_text\":\"Llegó de noche.\"}}]");
        QVERIFY(startReady(chat, withTools(calls)));
        RemoteServer server(&chat, nullptr);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();

        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        const QJsonArray desk = lastEvent(events.read("event: snapshot"), "snapshot").value(QLatin1String("desk")).toArray();
        QCOMPARE(desk.size(), 1);
        QCOMPARE(desk.first().toObject().value(QLatin1String("name")).toString(), QStringLiteral("capitulo-1.md"));
        QCOMPARE(desk.first().toObject().value(QLatin1String("words")).toInt(), 2);
        QVERIFY(desk.first().toObject().value(QLatin1String("editable")).toBool());

        std::unique_ptr<Peer> read(ask(port, "GET", "/api/desk?i=0", key));
        QCOMPARE(read->status(), 200);
        QVERIFY(read->read().endsWith("\r\n\r\n# Uno\n\nLlegó.\n"));
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/desk?i=1", key))->status(), 404);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/desk?i=0"))->status(), 401);

        // El modelo lo cambia: la ficha sale en el mensaje y la mesa, en el estado.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/send", key, R"({"text":"de noche"})"))->status(), 200);
        QTRY_VERIFY_WITH_TIMEOUT(chat.state() == ChatSession::State::Ready && chat.messages()->rowCount() == 2
                                     && !chat.messages()->index(1).data(MessageModel::CardsRole).toList().isEmpty(), 10000);
        const QVariantList cards = chat.messages()->index(1).data(MessageModel::CardsRole).toList();
        QCOMPARE(cards.size(), 1);
        QCOMPARE(cards.first().toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("desk"));
        // Deshacer: solo una ficha de la mesa que exista; la ruta y la versión
        // no las pone el móvil.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/desk/undo", key, R"({"row":0,"card":0})"))->status(), 409);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/desk/undo", key, R"({"row":1,"card":3})"))->status(), 409);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/desk/undo", key, R"({"row":1,"card":0})"))->status(), 200);
        QFile back(path);
        QVERIFY(back.open(QIODevice::ReadOnly));
        QCOMPARE(back.readAll(), QByteArray("# Uno\r\n\r\nLlegó.\r\n"));

        // Un fichero del móvil: queda en el PC, junto al otro, y en la mesa.
        const QByteArray notes = "{\"name\":\"notas.md\",\"data\":\"" + QByteArray("# Notas\n").toBase64() + "\"}";
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/desk/add", key, notes))->status(), 200);
        QCOMPARE(chat.desk()->count(), 2);
        QVERIFY(QFileInfo::exists(dir.filePath("notas.md")));
        // Otro con el mismo nombre no pisa al primero.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/desk/add", key, notes))->status(), 200);
        QVERIFY(QFileInfo::exists(dir.filePath("notas (2).md")));
        // Uno que no es texto no se queda, ni en la mesa ni en el disco.
        const QByteArray binary = "{\"name\":\"foto.md\",\"data\":\"" + QByteArray("a\0b", 3).toBase64() + "\"}";
        std::unique_ptr<Peer> refused(ask(port, "POST", "/api/desk/add", key, binary));
        QCOMPARE(refused->status(), 400);
        QVERIFY(!refused->json().value(QLatin1String("error")).toString().isEmpty());
        QVERIFY(!QFileInfo::exists(dir.filePath("foto.md")));
        QCOMPARE(chat.desk()->count(), 3);
        // La carpeta no la elige el móvil: solo cuenta el nombre.
        const QByteArray away = "{\"name\":\"../fuera.md\",\"data\":\"" + QByteArray("x").toBase64() + "\"}";
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/desk/add", key, away))->status(), 200);
        QVERIFY(QFileInfo::exists(dir.filePath("fuera.md")));
        // En el agente, la suya: la de la conversación nueva.
        chat.setMode(QStringLiteral("agent"));
        QCOMPARE(chat.desk()->count(), 0);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/desk/add", key, notes))->status(), 200);
        QCOMPARE(chat.desk()->count(), 1);
        QVERIFY(chat.desk()->files().first().startsWith(QDir(kDeskHome.path()).absolutePath()));
    }
};

QTEST_MAIN(RemoteDeskTest)
#include "test_remote_desk.moc"
