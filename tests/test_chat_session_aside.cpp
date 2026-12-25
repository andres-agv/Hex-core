// La tarjeta es de uno: mientras el Estudio genera, el chat y el agente se
// apartan, y al revés.
#include "chat_session_fixture.hpp"

class ChatSessionAsideTest : public QObject {
    Q_OBJECT
private slots:
    // Apartarse cierra el motor, no acepta mensajes ni despierta al escribir, y
    // al volver el mensaje siguiente lo carga con la conversación entera.
    void seApartaYVuelve() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QSignalSpy freed(&chat, &ChatSession::cardFreed);
        QVERIFY(chat.setAside(true));
        QTRY_COMPARE_WITH_TIMEOUT(freed.count(), 1, 5000);
        QVERIFY(!chat.runtime().running());
        chat.send(QStringLiteral("dos"));
        chat.wake();
        QTest::qWait(50);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QVERIFY(!chat.runtime().running());
        QVERIFY(!chat.backgroundReady());

        QVERIFY(chat.setAside(false));
        QVERIFY(!chat.runtime().running());   // no se carga hasta que haga falta
        chat.send(QStringLiteral("dos"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->rowCount(), 4);
        QCOMPARE(textAt(chat, 3), QStringLiteral("vale"));
        QCOMPARE(freed.count(), 1);
    }

    // Respondiendo o cargando, la tarjeta es del chat.
    void aMediaRespuestaNoSeAparta() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "una respuesta larga", "--drip", "20"}));
        chat.send(QStringLiteral("uno"));
        QVERIFY(!chat.setAside(true));
        QVERIFY(!chat.aside());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("una respuesta larga"));
        QVERIFY(chat.setAside(true));

        ChatSession loading;
        loading.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--slow-start", "200"});
        QVERIFY(!loading.setAside(true));
    }

    // Sin haber cargado nada, la tarjeta ya está libre.
    void enReposoLaDejaEnseguida() {
        ChatSession chat;
        chat.prepare(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QSignalSpy freed(&chat, &ChatSession::cardFreed);
        QVERIFY(chat.setAside(true));
        QTRY_COMPARE_WITH_TIMEOUT(freed.count(), 1, 1000);
    }

    // Elegir otro modelo mientras está aparte no lo carga: queda puesto.
    void otroModeloQuedaPuestoSinCargarse() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QVERIFY(chat.setAside(true));
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("otro.hnf"), {"--ctx", "500", "--bos", "<bos>"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.modelPath(), QStringLiteral("otro.hnf"), 5000);
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QVERIFY(!chat.runtime().running());
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("tercero.hnf"), {"--ctx", "600", "--bos", "<bos>"});
        QCOMPARE(chat.modelPath(), QStringLiteral("tercero.hnf"));
        QVERIFY(!chat.runtime().running());
        chat.setAside(false);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.messages()->rowCount(), 2, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.contextLength(), 600);
    }

    // El motor de imagen del chat también se cierra.
    void cierraTambienElDeImagen() {
        QTemporaryDir dir;
        ChatSession chat;
        chat.setImageModel(imageModel(dir));
        chat.setVramGb(100);
        QVERIFY(startReady(chat, withTools(QStringLiteral(
            "[{\"name\":\"create_image\",\"arguments\":{\"prompt\":\"a fox\"}}, \"hecho\"]"))));
        chat.send(QStringLiteral("un zorro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(chat.imageRuntime().running());
        QSignalSpy freed(&chat, &ChatSession::cardFreed);
        QVERIFY(chat.setAside(true));
        QTRY_COMPARE_WITH_TIMEOUT(freed.count(), 1, 5000);
        QVERIFY(!chat.imageRuntime().running() && !chat.runtime().running());
    }
};

QTEST_MAIN(ChatSessionAsideTest)
#include "test_chat_session_aside.moc"
