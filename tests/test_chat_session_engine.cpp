// El motor: reiniciar, cambiar de modelo y soltarlo sin uso.
#include "chat_session_fixture.hpp"

class ChatSessionEngineTest : public QObject {
    Q_OBJECT
private slots:
    // ---- Cambiar de motor o de modelo ----

    // Reiniciar cierra el motor y lanza otro con lo nuevo; lo que hay en pantalla
    // se conserva y el motor nuevo recibe la conversación en el turno siguiente.
    void reiniciarCambiaElMotorYConservaLaConversacion() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--ctx", "300", "--bos", "<bos>", "--reply", "vale"}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.contextLength(), 300);

        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("otro.hnf"), {"--ctx", "500", "--bos", "<bos>"});
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.contextLength(), 500);
        QCOMPARE(chat.messages()->rowCount(), 2);
        chat.send(QStringLiteral("dos"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>uno\n<assistant>vale\n<user>dos\nñ"));
    }

    // ---- Soltar el modelo sin uso ----

    // Pasado el tiempo sin uso se cierra el motor; la sesión sigue lista con la
    // conversación, y el mensaje siguiente lo vuelve a cargar y se la lleva entera.
    void sinUsoSeSueltaYElMensajeSiguienteLoVuelveACargar() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QSignalSpy asleep(&chat, &ChatSession::asleepChanged);
        chat.setUnloadAfterMs(150);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        QCOMPARE(asleep.count(), 1);
        QVERIFY(!chat.runtime().running());
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QVERIFY(chat.error().isEmpty());
        QCOMPARE(chat.messages()->rowCount(), 2);
        QCOMPARE(chat.architecture(), QStringLiteral("fake"));   // lo que se sabe del modelo sigue

        chat.send(QStringLiteral("dos"));
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QVERIFY(!chat.asleep());
        QCOMPARE(chat.messages()->rowCount(), 4);
        QTRY_COMPARE_WITH_TIMEOUT(textAt(chat, 3), QStringLiteral(
            "pre: <bos><user>uno\n<assistant>pre: <bos><user>uno\nñ\n<user>dos\nñ"), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // Y sin uso otra vez, se vuelve a soltar.
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
    }

    // Cuando formatea el motor, el motor nuevo recibe la conversación entera.
    void sinPlantillaTambienSeVuelveACargar() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(textAt(chat, 3), QStringLiteral("eco[3]: sigue"), 5000);
        QVERIFY(chat.runtime().running());
    }

    // Con 0, o quitándolo antes de tiempo, no se suelta.
    void conCeroNoSeSuelta() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        chat.setUnloadAfterMs(150);
        chat.setUnloadAfterMs(0);
        QTest::qWait(400);
        QVERIFY(!chat.asleep());
        QVERIFY(chat.runtime().running());
    }

    // Mientras responde no cuenta el tiempo.
    void mientrasRespondeNoSeSuelta() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        chat.setUnloadAfterMs(100);
        chat.send(QStringLiteral("lento"));
        QTest::qWait(250);
        QVERIFY(!chat.asleep());
        QCOMPARE(chat.state(), ChatSession::State::Generating);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
    }

    // Cambiar de modelo con el motor soltado lo carga ya, sin esperar a un mensaje.
    void reiniciarConElModeloSoltado() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--ctx", "300"}));
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("otro.hnf"), {"--ctx", "500"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!chat.asleep());
        QVERIFY(chat.runtime().running());
        QCOMPARE(chat.contextLength(), 500);
    }

    // ---- Abrir Hex sin cargar el modelo ----

    // Preparado, queda listo y en reposo sin lanzar nada; `wake` (empezar a
    // escribir) lo carga, y el mensaje sale con el modelo ya cargado.
    void preparadoNoCargaHastaQueSeEscribe() {
        ChatSession chat;
        chat.prepare(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--ctx", "300"});
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QVERIFY(chat.asleep());
        QVERIFY(!chat.runtime().running());
        QTest::qWait(200);
        QVERIFY(!chat.runtime().running());

        chat.wake();
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!chat.asleep());
        QCOMPARE(chat.contextLength(), 300);
        chat.wake();   // ya cargado: nada
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(textAt(chat, 1), QStringLiteral("eco: hola"), 5000);
    }

    // Un mensaje sin haber cargado nunca (desde el móvil, que no avisa al
    // escribir): se carga y el mensaje sale entonces, una sola vez.
    void unMensajeSinCargarNuncaEsperaALaCarga() {
        ChatSession chat;
        chat.prepare(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        chat.send(QStringLiteral("hola"));
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QCOMPARE(chat.messages()->rowCount(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(chat.messages()->rowCount(), 2, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(textAt(chat, 1), QStringLiteral("eco: hola"), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->rowCount(), 2);
    }

    // Si esa carga falla, el mensaje guardado no sale después con otro motor.
    void siLaPrimeraCargaFallaElMensajeNoQuedaGuardado() {
        ChatSession chat;
        chat.prepare(QStringLiteral("no-existe-este-runtime"), QStringLiteral("modelo.hnf"));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Failed, 5000);
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QTest::qWait(200);
        QCOMPARE(chat.messages()->rowCount(), 0);
    }

    // Un mensaje que espera a que el motor despierte es un turno a medias aunque
    // el estado sea `Loading`: ni cambiar de modo, ni borrar la conversación, ni
    // cambiar de modelo lo dejan sin sitio donde contestar.
    void conUnMensajeEsperandoAlMotorNoSeTocaLaConversacion() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--ctx", "300", "--bos", "<bos>"}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!chat.busy());
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);
        const qint64 conversation = chat.currentConversation();

        chat.send(QStringLiteral("dos"));
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QVERIFY(chat.busy());
        chat.setMode(QStringLiteral("agent"));
        QCOMPARE(chat.mode(), QStringLiteral("chat"));
        chat.deleteConversation(conversation);
        QCOMPARE(chat.currentConversation(), conversation);
        QCOMPARE(store.messages(conversation).size(), 4);
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("otro.hnf"), {"--ctx", "500", "--bos", "<bos>"});
        QCOMPARE(chat.messages()->rowCount(), 4);

        // El turno sale con la conversación entera y se contesta en su fila.
        QTRY_COMPARE_WITH_TIMEOUT(textAt(chat, 3), QStringLiteral(
            "pre: <bos><user>uno\n<assistant>pre: <bos><user>uno\nñ\n<user>dos\nñ"), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!chat.busy());
        QCOMPARE(chat.contextLength(), 300);
    }

    // Parar ese mensaje lo deja sin enviar: el motor acaba de cargar, no
    // contesta, y el mensaje siguiente no lo lleva.
    void pararUnMensajeQueEsperaAlMotor() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.setUnloadAfterMs(100);
        QTRY_VERIFY_WITH_TIMEOUT(chat.asleep(), 5000);
        chat.setUnloadAfterMs(0);

        QSignalSpy waiting(&chat, &ChatSession::waitingChanged);
        chat.send(QStringLiteral("dos"));
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        // Quien pinta el botón de parar lo sabe: hay un mensaje esperando.
        QVERIFY(chat.waiting());
        QCOMPARE(waiting.count(), 1);
        chat.stop();
        QVERIFY(!chat.waiting());
        QCOMPARE(waiting.count(), 2);
        QVERIFY(!chat.busy());
        QCOMPARE(textAt(chat, 3, MessageModel::NoteRole), QStringLiteral("cancelled"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).isEmpty());

        chat.send(QStringLiteral("tres"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 5), QStringLiteral(
            "pre: <bos><user>uno\n<assistant>pre: <bos><user>uno\nñ\n<user>tres\nñ"));
    }

    // Cambiar de idea mientras el modelo carga: vale lo último pedido.
    void reiniciarMientrasCarga() {
        ChatSession chat;
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), {"--ctx", "300"});
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("otro.hnf"), {"--ctx", "400"});
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("otro.hnf"), {"--ctx", "500"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.contextLength(), 500);
    }

    // Tras un motor que no arranca, elegir uno bueno lo arregla sin cerrar nada.
    void reiniciarTrasUnFallo() {
        ChatSession chat;
        chat.start(QStringLiteral("no-existe-este-runtime"), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Failed, 5000);
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(chat.error().isEmpty());
    }

    // A media respuesta no se cambia de modelo.
    void aMediaRespuestaNoSeReinicia() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--ctx", "300"}));
        chat.send(QStringLiteral("lento"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("otro.hnf"), {"--ctx", "500"});
        QCOMPARE(chat.state(), ChatSession::State::Generating);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.contextLength(), 300);
    }
};

QTEST_MAIN(ChatSessionEngineTest)
#include "test_chat_session_engine.moc"
