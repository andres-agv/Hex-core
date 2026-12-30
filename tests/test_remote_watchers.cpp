// Los observadores desde el móvil (remote_watchers.cpp): la lista con el
// estado, la salida, y parar, reactivar y borrar por su número.
#include <QJsonArray>
#include <QTest>

#include <memory>

#include "hexcore/chat_session.hpp"
#include "hexcore/notices.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "remote_peer.hpp"
#include "watcher_fixture.hpp"

using namespace hexcore;

class RemoteWatchersTest : public QObject {
    Q_OBJECT
private slots:
    void losObservadoresDesdeElMovil() {
        ChatSession chat;
        Watchers watchers;
        QVERIFY(watchers.open({}));
        const qint64 id = watchers.create(wanted("la web", watching("código 200"), "always"), nullptr);
        QVERIFY(id);
        QTRY_VERIFY_WITH_TIMEOUT(watchers.output(id).contains(QStringLiteral("200")), 20000);
        RemoteServer server(&chat, nullptr);
        server.setWatchers(&watchers);
        server.setPreferredPort(0);
        server.setAnyPeerForTests(true);
        server.setLanEnabled(true);
        const int port = server.port();
        const QByteArray key = server.pairedDevices().join(QStringLiteral("Pixel")).toUtf8();
        const QByteArray number = QByteArray::number(id);

        Peer events(port);
        QVERIFY(events.send("GET", "/api/events", key));
        const QJsonObject lists =
            lastEvent(events.read("event: snapshot"), "snapshot").value(QLatin1String("watchers")).toObject();
        const QJsonArray active = lists.value(QLatin1String("active")).toArray();
        QCOMPARE(active.size(), 1);
        QCOMPARE(active.first().toObject().value(QLatin1String("name")).toString(), QStringLiteral("la web"));
        QVERIFY(!active.first().toObject().contains(QLatin1String("log")));

        // Un aviso llega a la página abierta tal cual.
        server.notify({QStringLiteral("watcher"), QStringLiteral("la web"), QStringLiteral("caída"), 7});
        const QJsonObject notice = lastEvent(events.read("event: notice"), "notice");
        QCOMPARE(notice.value(QLatin1String("text")).toString(), QStringLiteral("caída"));
        QCOMPARE(notice.value(QLatin1String("conversation")).toInt(), 7);

        std::unique_ptr<Peer> output(ask(port, "GET", "/api/watcher?id=" + number, key));
        QCOMPARE(output->status(), 200);
        QVERIFY(output->read().contains("código 200"));
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/watcher?id=" + number))->status(), 401);
        QCOMPARE(std::unique_ptr<Peer>(ask(port, "GET", "/api/watcher?id=99", key))->status(), 404);

        const auto act = [&](const QByteArray& action, const QByteArray& which) {
            return std::unique_ptr<Peer>(ask(port, "POST", "/api/watcher", key,
                                             "{\"id\":" + which + ",\"action\":\"" + action + "\"}"))->status();
        };
        QCOMPARE(act("stop", number), 200);
        QTRY_COMPARE_WITH_TIMEOUT(watchers.find(id)->reason, QStringLiteral("person"), 10000);
        // Ya parado, y lo que no existe.
        QCOMPARE(act("stop", number), 409);
        QCOMPARE(act("stop", "99"), 409);
        QCOMPARE(act("create", number), 409);
        QCOMPARE(act("resume", number), 200);
        QCOMPARE(watchers.activeCount(), 1);
        QCOMPARE(act("delete", number), 200);
        QTRY_VERIFY_WITH_TIMEOUT(watchers.all().isEmpty(), 10000);
    }
};

QTEST_MAIN(RemoteWatchersTest)
#include "test_remote_watchers.moc"
