// Las conversaciones desde el móvil (remote_conversations.cpp): anclar, renombrar
// y eliminar por su número, sobre una ChatSession con el motor de mentira.
#include <QJsonArray>
#include <QJsonObject>

#include "chat_session_fixture.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "remote_peer.hpp"

using namespace hexcore;

class RemoteConversationsTest : public QObject {
    Q_OBJECT
private slots:
    void anclarRenombrarYEliminar() {
        ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        const auto saved = [&](const QString& title, const QString& mode) {
            const qint64 id = store.createConversation(title, QStringLiteral("fake"), mode);
            store.appendMessage(id, QStringLiteral("user"), title);
            return id;
        };
        const qint64 first = saved(QStringLiteral("la primera"), QStringLiteral("chat"));
        const qint64 second = saved(QStringLiteral("la segunda"), QStringLiteral("chat"));
        const qint64 agent = saved(QStringLiteral("del agente"), QStringLiteral("agent"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        RemoteServer server(&chat, &store);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();
        const auto act = [&](qint64 id, const QByteArray& action, const QByteArray& more = {}) {
            return std::unique_ptr<Peer>(ask(port, "POST", "/api/conversation", key,
                                             "{\"id\":" + QByteArray::number(id) + ",\"action\":\"" + action + "\"" + more + "}"))
                ->status();
        };

        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        QVERIFY(events.read("event: snapshot").contains("la segunda"));

        // Anclada, va la primera, y la página abierta se entera.
        QCOMPARE(act(first, "pin"), 200);
        QVERIFY(store.conversation(first).pinned);
        const QJsonArray list =
            lastEvent(events.read("event: conversations"), "conversations").value(QLatin1String("list")).toArray();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.first().toObject().value(QLatin1String("id")).toInteger(), first);
        QVERIFY(list.first().toObject().value(QLatin1String("pinned")).toBool());
        QCOMPARE(act(first, "unpin"), 200);
        QVERIFY(!store.conversation(first).pinned);

        QCOMPARE(act(second, "rename", ",\"title\":\"  Recetas  \""), 200);
        QCOMPARE(store.conversation(second).title, QStringLiteral("Recetas"));
        QCOMPARE(act(second, "rename", ",\"title\":\"  \""), 409);
        QCOMPARE(store.conversation(second).title, QStringLiteral("Recetas"));

        // Sin clave, una que no existe, una del otro modo y algo que no se puede hacer.
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "POST", "/api/conversation", {}, R"({"id":1,"action":"delete"})"))->status(), 401);
        QCOMPARE(act(99, "delete"), 404);
        QCOMPARE(act(agent, "delete"), 404);
        QCOMPARE(act(first, "vaciar"), 409);
        QCOMPARE(store.conversations().size(), 3);

        // La de la pantalla no se borra a media respuesta; otra, sí.
        chat.openConversation(second);
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        QCOMPARE(act(second, "delete"), 409);
        QCOMPARE(act(first, "delete"), 200);
        QCOMPARE(store.conversation(first).id, 0);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(chat.currentConversation(), second);
        QCOMPARE(act(second, "delete"), 200);
        QCOMPARE(chat.currentConversation(), 0);
        QCOMPARE(chat.messages()->rowCount(), 0);
        QVERIFY(store.conversations(QStringLiteral("chat")).isEmpty());
        QCOMPARE(store.conversation(agent).title, QStringLiteral("del agente"));
    }
};

QTEST_MAIN(RemoteConversationsTest)
#include "test_remote_conversations.moc"
