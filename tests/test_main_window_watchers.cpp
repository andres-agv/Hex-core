// Los observadores en la barra lateral: los que corren, los desactivados
// plegados, y pararlos, reactivarlos y borrarlos desde ahí.
#include "window_test_support.hpp"

#include "background.hpp"
#include "hexcore/hex_host.hpp"
#include "watcher_fixture.hpp"

class MainWindowWatchersTest : public WindowTestBase {
    Q_OBJECT
private:
    static bool press(QQuickWindow* window, const char* name) {
        QQuickItem* item = shown(window->contentItem(), QLatin1String(name));
        return item && item->isEnabled() && QMetaObject::invokeMethod(item, "clicked");
    }
    static void shoot(QQuickWindow* window, const QString& name) {
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (folder.isEmpty())
            return;
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(500);
        QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_observadores_%1.png").arg(name))));
    }

private slots:
    void init() { resetSettings(); }

    void enLaBarraLateral() {
        QVERIFY(hexui::installTranslation(QLocale(QLocale::Spanish)));
        ChatSession session;
        session.setMode(QStringLiteral("agent"));
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 860);
        // Sin ninguno no ocupa sitio.
        QVERIFY(!window->findChild<QQuickItem*>("runningTasks")->isVisible());
        hexcore::Watchers& watchers = *engine.findChild<hexcore::HexHost*>()->watchers();
        const qint64 web = watchers.create(wanted("La web de la tienda", watching("código 200"), "always"), nullptr);
        const qint64 cache = watchers.create(wanted("Quién llena la caché", watching("nada"), "for", 90), nullptr);
        const qint64 failed = watchers.create(wanted("La copia de seguridad", ending("sin red", 2)), nullptr);
        QVERIFY(web && cache && failed);
        QTRY_COMPARE_WITH_TIMEOUT(watchers.activeCount(), 2, 30000);
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("runningTask")));
        QVERIFY(paintedWith(window->contentItem(), QStringLiteral("watcherState"), QStringLiteral("Siempre")));
        QVERIFY(paintedWith(window->contentItem(), QStringLiteral("watcherState"), QStringLiteral("Acaba en 1 h 30 min")));
        // Los desactivados, plegados, con cuántos.
        QVERIFY(!shown(window->contentItem(), QStringLiteral("stoppedTask")));
        QCOMPARE(textOf(window, "inactiveWatchersToggle"), QStringLiteral("Desactivados (1)"));
        QVERIFY(press(window, "inactiveWatchersToggle"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("stoppedTask")));
        QVERIFY(paintedWith(window->contentItem(), QStringLiteral("watcherState"), QStringLiteral("Falló")));
        shoot(window, QStringLiteral("lista"));

        // Pulsarlo enseña su salida en el panel.
        QVERIFY(press(window, "stoppedTask"));
        QTRY_VERIFY(window->property("sidePanelOpen").toBool());
        // Borrar el que falló; parar uno de los que corren, que pasa abajo.
        QVERIFY(press(window, "deleteStoppedTask"));
        QTRY_VERIFY(!watchers.find(failed));
        QVERIFY(press(window, "stopRunningTask"));
        QTRY_COMPARE_WITH_TIMEOUT(watchers.activeCount(), 1, 10000);
        QTRY_COMPARE(textOf(window, "inactiveWatchersToggle"), QStringLiteral("Desactivados (1)"));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("resumeStoppedTask")));
        QVERIFY(press(window, "resumeStoppedTask"));
        QTRY_COMPARE(watchers.activeCount(), 2);
#ifndef Q_OS_WIN
        // El que tarda en acabar lo dice, y sin botón de parar.
        const qint64 slow = watchers.create(wanted("Terco", stubborn()), nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(watchers.output(slow).contains(QStringLiteral("hijo")), 20000);
        QVERIFY(press(window, "stopRunningTask"));
        QTRY_VERIFY(paintedWith(window->contentItem(), QStringLiteral("watcherState"), QStringLiteral("Parándose…")));
        QTRY_COMPARE_WITH_TIMEOUT(watchers.find(slow)->state, QStringLiteral("stopped"), 10000);
#endif
    }

    // Lo que avisa uno con encargo: el agente se pone, en la conversación sale con
    // el ojo y no como algo que dijera la persona; y pulsar un aviso lleva a ella.
    void loQueAvisaSeVe() {
        QVERIFY(hexui::installTranslation(QLocale(QLocale::Spanish)));
        hexcore::ConversationStore store;
        QVERIFY(store.open(QStringLiteral(":memory:")));
        ChatSession session;
        session.setStore(&store);
        session.setMode(QStringLiteral("agent"));
        m_settings.setAgentTools({"run_command", "watchers"});
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, session, m_settings);
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->resize(1280, 860);
        auto* host = engine.findChild<hexcore::HexHost*>();
        hexui::Background background(window, m_settings, QStringLiteral("hex-prueba-avisos"));
        hexui::connectNotices(engine, background);
        host->waker()->setTimesForTests(0, 0);
        session.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                      {"--bos", "<bos>", "--ctx", "30000", "--tools", "--calls", "[]"});
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSession::State::Ready, 10000);
        session.send(QStringLiteral("vigila la web y si se cae, reiníciala"));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSession::State::Ready, 10000);
        const qint64 conversation = session.currentConversation();
        QVERIFY(conversation > 0);
        hexcore::Watcher w = wanted("La web", watching("HEX_EVENT: no responde (503)"), "always", 0, conversation);
        w.wake = QStringLiteral("Reinicia el servicio web");
        // A medio escribir en otra conversación no se la cambia.
        session.newConversation();
        auto* input = shown(window->contentItem(), QStringLiteral("input"));
        QVERIFY(input);
        input->setProperty("text", QStringLiteral("estoy en ello"));
        QVERIFY(window->property("drafting").toBool());
        QVERIFY(host->watchers()->create(w, nullptr));
        QTRY_COMPARE_WITH_TIMEOUT(host->waker()->waitingForTests(), 1, 20000);
        QTest::qWait(300);
        QCOMPARE(session.currentConversation(), 0);
        input->setProperty("text", QString());
        host->waker()->tryAgain();
        QTRY_COMPARE_WITH_TIMEOUT(session.currentConversation(), conversation, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(shown(window->contentItem(), QStringLiteral("watcherLine")), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(shown(window->contentItem(), QStringLiteral("watcherLine"))->property("text").toString(),
                 QStringLiteral("«La web»: no responde (503)"));
        shoot(window, QStringLiteral("aviso"));

        // Con los ajustes abiertos y en otra conversación, pulsar el aviso.
        session.newConversation();
        window->setProperty("showSettings", true);
        QVERIFY(QMetaObject::invokeMethod(window, "openNotice", Q_ARG(QVariant, QStringLiteral("watcher")),
                                          Q_ARG(QVariant, double(conversation))));
        QVERIFY(!window->property("showSettings").toBool());
        QCOMPARE(session.currentConversation(), conversation);
    }
};

QTEST_MAIN(MainWindowWatchersTest)
#include "test_main_window_watchers.moc"
