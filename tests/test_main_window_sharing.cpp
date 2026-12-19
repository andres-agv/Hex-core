// El motor entre equipos en la ventana: prestar el de este (Acceso externo) y
// usar el de otro (Motor y modelo). Este mismo equipo hace de los dos, por
// 127.0.0.1 y con el motor de mentira.
#include "window_test_support.hpp"

#include <QFile>
#include <QTemporaryDir>

#include "hexcore/remote/engine_link.hpp"
#include "hexcore/remote/engine_server.hpp"

using hexcore::EngineLink;
using hexcore::EngineServer;

class MainWindowSharingTest : public WindowTestBase {
    Q_OBJECT

private slots:
    void init() { resetSettings(); }

    void prestarYUsarElMotorDeOtroEquipo() {
        hexui::installTranslation(QLocale("es"));
        QTemporaryDir models;
        {
            QFile model(models.filePath(QStringLiteral("modelo.hnf")));
            QVERIFY(model.open(QIODevice::WriteOnly));
            model.write("hnf");
        }
        m_settings.setModelsFolder(models.path());
        ChatSession chat;
        QQmlApplicationEngine engine;
        hexui::loadMainWindow(engine, chat, m_settings);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1100, 900);
        auto* lender = qvariant_cast<EngineServer*>(window->property("lender"));
        auto* link = qvariant_cast<EngineLink*>(window->property("engineLink"));
        QVERIFY(lender && link);
        // Este equipo hace de los dos.
        link->setSelfAllowedForTests(true);
        lender->setPortsForTests(0, 0);
        lender->setAnyPeerForTests(true);
        lender->setExtraArgumentsForTests({QStringLiteral("--tokens-per-second"), QStringLiteral("41.5")});

        // Prestar el motor: se enciende en Acceso externo y espera al primero.
        window->setProperty("showSettings", true);
        window->setProperty("settingsSection", 8);
        QQuickItem* on = nullptr;
        QTRY_VERIFY((on = shown(window->contentItem(), QStringLiteral("lendOn"))));
        QVERIFY(QMetaObject::invokeMethod(on, "clicked"));
        QVERIFY(m_settings.lendEngine());
        QVERIFY(lender->listening());
        QTRY_VERIFY(paintedWith(window->contentItem(), QStringLiteral("lendState"), QStringLiteral("Otro equipo")));

        // Otro equipo se empareja (sin pedir nada) y sale en la lista.
        hexcore::Settings other;
        EngineLink otherLink(&other);
        otherLink.setSelfAllowedForTests(true);
        QSignalSpy otherPaired(&otherLink, &EngineLink::paired);
        otherLink.pair(QStringLiteral("127.0.0.1"), lender->port());
        QVERIFY(otherPaired.wait(5000));
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("lendRemoveDevice")));
        const QString folder = qEnvironmentVariable("HEXCORE_SCREENSHOT");
        if (!folder.isEmpty()) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_prestar_motor.png"))));
        }

        // Y esta ventana usa el motor de «otro equipo» (el suyo, por la red).
        window->setProperty("settingsSection", 0);
        QQuickItem* remote = nullptr;
        QTRY_VERIFY((remote = shown(window->contentItem(), QStringLiteral("engineWhereRemote"))));
        QVERIFY(QMetaObject::invokeMethod(remote, "clicked"));
        QVERIFY(m_settings.remoteEngine());
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteEngineSearch")));
        QVERIFY(paintedWith(window->contentItem(), QStringLiteral("status"), QStringLiteral("emparejado")));
        link->pair(QStringLiteral("127.0.0.1"), lender->port());
        QTRY_VERIFY2_WITH_TIMEOUT(m_settings.remotePaired(), qPrintable(link->pairError()), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(link->modelsState(), QStringLiteral("ok"), 5000);
        QCOMPARE(link->models().size(), 1);
        QTRY_VERIFY(shown(window->contentItem(), QStringLiteral("remoteEngineState")));

        // Elegido su modelo, se carga allí y se conversa aquí.
        m_settings.setRemoteModel(QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 8000);
        QVERIFY(chat.runtime().remote());
        QTRY_VERIFY(!lender->lentTo().isEmpty());
        chat.send(QStringLiteral("hola desde el portátil"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 8000);
        QQuickItem* state = paintedWith(window->contentItem(), QStringLiteral("engineState"), QStringLiteral("en "));
        QVERIFY(state);
        // La velocidad llega también por la red, y va delante del nombre del
        // equipo: si no cabe todo, lo que se corta es el nombre.
        QVERIFY(chat.tokensPerSecond() > 0);
        const QString stateText = state->property("text").toString();
        QVERIFY2(stateText.indexOf(QStringLiteral("tok/s")) > 0
                     && stateText.indexOf(QStringLiteral("tok/s")) < stateText.indexOf(QStringLiteral(" en ")),
                 qPrintable(stateText));
        if (!folder.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(QDir(folder).filePath(QStringLiteral("hex-core_motor_remoto.png"))));
        }

        // Y de vuelta a este equipo.
        QVERIFY(QMetaObject::invokeMethod(shown(window->contentItem(), QStringLiteral("engineWhereHere")), "clicked"));
        QVERIFY(!m_settings.remoteEngine());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 8000);
        QVERIFY(!chat.runtime().remote());
    }
};

QTEST_MAIN(MainWindowSharingTest)
#include "test_main_window_sharing.moc"
