// Turnos: enviar, parar, plantilla, recorte de contexto, respuestas cortadas y pensamiento.
#include "chat_session_fixture.hpp"

#include <QElapsedTimer>

class ChatSessionTurnTest : public QObject {
    Q_OBJECT
private slots:
    void cargaYPublicaElModelo() {
        ChatSession chat;
        QCOMPARE(chat.state(), ChatSession::State::Idle);
        QSignalSpy model(&chat, &ChatSession::modelChanged);
        chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"));
        QCOMPARE(chat.state(), ChatSession::State::Loading);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(model.count(), 1);
        QCOMPARE(chat.architecture(), QStringLiteral("fake"));
        QCOMPARE(chat.contextLength(), 4096);
        QVERIFY(chat.vision());
    }

    void unMensajeDejaPreguntaYRespuesta() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("  hola  "));
        QCOMPARE(chat.state(), ChatSession::State::Generating);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 0, MessageModel::RoleRole), QStringLiteral("user"));
        QCOMPARE(textAt(chat, 0), QStringLiteral("hola"));
        QCOMPARE(textAt(chat, 1, MessageModel::RoleRole), QStringLiteral("assistant"));
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco: hola"));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
    }

    void noEnviaVaciosNiMientrasGenera() {
        ChatSession chat;
        chat.send(QStringLiteral("antes de cargar"));
        QCOMPARE(chat.messages()->rowCount(), 0);
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("   "));
        QCOMPARE(chat.messages()->rowCount(), 0);
        chat.send(QStringLiteral("lento"));
        chat.send(QStringLiteral("otro"));
        QCOMPARE(chat.messages()->rowCount(), 2);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
    }

    void pararDejaLaNotaYVuelveAEstarLibre() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("lento"));
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("eco: sigue"));
    }

    void conversacionNuevaVaciaLaLista() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.newConversation();
        QCOMPARE(chat.messages()->rowCount(), 0);
        QCOMPARE(chat.contextUsed(), 0);
        chat.send(QStringLiteral("otra vez"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco: otra vez"));
    }

    // Un motor antiguo no anuncia los tokens que la plantilla necesita: aunque
    // el HNF la traiga, formatea el motor, y queda dicho por qué.
    void conUnMotorAntiguoFormateaElMotor() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        QVERIFY(!chat.usesModelTemplate());
        QVERIFY(chat.templateNote().contains(QStringLiteral("tokens")));
    }

    // Un modelo sin token inicial (lo anuncia como null) usa la plantilla igual.
    void sinTokenInicialLaPlantillaSeUsaIgual() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "null"}));
        QVERIFY(chat.usesModelTemplate());
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <user>hola\nñ"));
    }

    void sinPlantillaFormateaElMotor() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--no-template"}));
        QVERIFY(!chat.usesModelTemplate());
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco: hola"));
    }

    // Plantilla en el HNF y tokens anunciados: el prompt lo formatea el cliente,
    // con la conversación entera en cada turno.
    void conPlantillaEnviaLaConversacionFormateada() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QVERIFY(chat.usesModelTemplate());
        QVERIFY(chat.templateNote().isEmpty());

        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 0), QStringLiteral("hola"));
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>hola\nñ"));
        QCOMPARE(chat.lastPrefillReused(), 7);

        // El segundo turno lleva la pregunta, la respuesta anterior y la nueva.
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral(
            "pre: <bos><user>hola\n<assistant>pre: <bos><user>hola\nñ\n<user>sigue\nñ"));
    }

    void conPlantillaUnaRespuestaCortadaSigueEnLaConversacion() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("lento"));
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // La respuesta cortada (vacía) ocupa su turno: es lo que el motor tiene.
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>lento\n<assistant>\n<user>otra\nñ"));
    }

    void conPlantillaConversacionNuevaEmpiezaDeCero() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.newConversation();
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>otra\nñ"));
    }

    // Contexto de 300 «tokens» (el motor de mentira cuenta un carácter por token).
    void alLlenarseElContextoSueltaLosTurnosAntiguos() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "300", "--reply", "vale"}));
        QCOMPARE(chat.contextLength(), 300);
        for (int i = 0; i < 12; ++i) {
            chat.send(QStringLiteral("mensaje %1 con algo de relleno detrás").arg(i, 2));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            // Ningún turno falla: el recorte ocurre antes de que el motor lo rechace.
            QCOMPARE(textAt(chat, 2 * i + 1), QStringLiteral("vale"));
            QVERIFY(textAt(chat, 2 * i + 1, MessageModel::NoteRole).isEmpty());
            QVERIFY(chat.contextUsed() < 300);
        }
        // En pantalla sigue todo; al modelo ya no le llegan los primeros.
        QCOMPARE(chat.messages()->rowCount(), 24);
        QVERIFY(chat.trimmedMessages() > 0);
        QVERIFY(chat.compactions() > 0);
        QCOMPARE(chat.trimmedMessages() % 2, 0);
    }

    // Un mensaje que no cabe junto a lo anterior: el motor lo rechaza, se sueltan
    // turnos antiguos y el mismo mensaje se repite sin que la persona haga nada.
    void siElMotorDiceQueNoCabeRecortaYRepite() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "300", "--reply", "vale"}));
        for (int i = 0; i < 2; ++i) {
            chat.send(QString(30, QLatin1Char('a')));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        }
        QCOMPARE(chat.trimmedMessages(), 0);
        QCOMPARE(chat.compactions(), 0);
        chat.send(QString(200, QLatin1Char('b')));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 5), QStringLiteral("vale"));
        QVERIFY(textAt(chat, 5, MessageModel::NoteRole).isEmpty());
        QCOMPARE(chat.trimmedMessages(), 2);
    }

    // Un mensaje que no cabe ni solo: se dice, y la conversación sigue viva.
    void unMensajeQueNoCabeNiSoloDaElMotivo() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "300", "--reply", "vale"}));
        chat.send(QString(400, QLatin1Char('c')));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).contains(QStringLiteral("no cabe")));
        chat.send(QStringLiteral("corto"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("vale"));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
    }

    void siElMotorNoArrancaQuedaElMotivo() {
        ChatSession chat;
        chat.start(QStringLiteral("no-existe-este-runtime"), QStringLiteral("modelo.hnf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Failed, 5000);
        QVERIFY(!chat.error().isEmpty());
    }

    void siElMotorMuereNoSeQuedaGenerando() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("lento"));
        chat.runtime().send({{"type", "shutdown"}});   // el falso lo toma como fin
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Failed, 5000);
        QVERIFY(!chat.error().isEmpty());
    }

    // ---- Respuestas cortadas ----

    // Una respuesta que llega al tope de longitud se sigue sola: la persona ve
    // una respuesta entera, y eso es lo que se guarda.
    void unaRespuestaLargaSeSigueSola() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "abcdefghij", "--block", "4"}));
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        chat.send(QStringLiteral("cuenta"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("abcdefghij"));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        QCOMPARE(turns.count(), 3);   // abcd, efgh, ij
        QCOMPARE(failures.count(), 0);
        QCOMPARE(store.messages(chat.currentConversation())[1].text, QStringLiteral("abcdefghij"));
        // Y la conversación sigue con la respuesta entera en su sitio.
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("abcdefghij"));
        QCOMPARE(chat.messages()->rowCount(), 4);
    }

    // Tiene un límite: pasado ese número de tramos se queda cortada y se dice.
    void unaRespuestaSinFinSeCortaAlCuartoTramo() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "abcdefghijklmnopqrstuvwxyz", "--block", "4"}));
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
        chat.send(QStringLiteral("cuenta"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("abcdefghijklmnop"));
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("max_tokens"));
        QCOMPARE(turns.count(), 4);
    }

    // Cuando formatea el motor no hay cómo dejarle el turno abierto: se queda cortada.
    void sinPlantillaUnaRespuestaCortadaNoSeSigue() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--reply", "abcdefghij", "--block", "4"}));
        QVERIFY(!chat.usesModelTemplate());
        chat.send(QStringLiteral("cuenta"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("abcd"));
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("max_tokens"));
    }

    // El contexto se llena a media respuesta: se sueltan los turnos antiguos y
    // la respuesta sigue donde iba, sin que se note más que en la cuenta.
    void siElContextoSeLlenaAMediaRespuestaSigue() {
        QString reply;
        for (int i = 0; i < 70; ++i)
            reply += QChar(i < 26 ? 'A' + i : i < 52 ? 'a' + i - 26 : '0' + (i - 52) % 10);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "300", "--reply", reply, "--block", "200"}));
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        chat.send(QStringLiteral("a"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), reply);
        QCOMPARE(chat.trimmedMessages(), 0);

        chat.send(QString(180, QLatin1Char('x')));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), reply);
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
        QCOMPARE(turns.count(), 3);          // el primero, el que se llenó y el que siguió
        QCOMPARE(failures.count(), 0);
        QCOMPARE(chat.trimmedMessages(), 2);
        QCOMPARE(chat.messages()->rowCount(), 4);   // en pantalla sigue todo
    }

    // Si no hay turnos antiguos que soltar, se queda cortada y se dice.
    void siNoHayNadaQueSoltarLaRespuestaSeQuedaCortada() {
        QString reply;
        for (int i = 0; i < 70; ++i)
            reply += QChar(i < 26 ? 'A' + i : i < 52 ? 'a' + i - 26 : '0' + (i - 52) % 10);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "120", "--reply", reply, "--block", "200"}));
        chat.send(QString(60, QLatin1Char('x')));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(reply.startsWith(textAt(chat, 1)));
        QVERIFY(textAt(chat, 1).size() < reply.size());
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("context_full"));
    }

    // ---- Pensamiento ----

    // Si el motor no anuncia que el modelo piensa, no se le pide aunque se quiera.
    void sinAnuncioNoSePidePensar() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QVERIFY(!chat.canThink());
        chat.setThinkingLevel(2);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 1).startsWith(QStringLiteral("pre: ")));
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("effort")));
        QVERIFY(textAt(chat, 1, MessageModel::ThinkingRole).isEmpty());
    }

    // La plantilla deja el razonamiento abierto: lo que llega hasta la marca de
    // cierre va aparte, el motor recibe el tope y el aviso, y a la conversación
    // solo pasa la respuesta.
    // El modelo cierra el razonamiento, contesta y vuelve a «cerrarlo»: la
    // respuesta es la que ya dio, y Hex lo corta sin que cuente como parado.
    void unCierreSueltoAcabaLaRespuesta() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--think", "--ctx", "30000"}));
        chat.setThinkingLevel(1);
        chat.send(QStringLiteral("se repite"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("una respuesta"));
        QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), QStringLiteral("cavilo"));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        // Y la conversación sigue (el motor de mentira lo repite: el prompt
        // aún lleva «se repite»), sin que el corte anterior deje nada a medias.
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->rowCount(), 4);
        QCOMPARE(textAt(chat, 3), QStringLiteral("una respuesta"));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
    }

    void piensaYElRazonamientoVaAparte() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--think", "--ctx", "30000", "--drop-reasoning"}));
        QVERIFY(chat.canThink());
        chat.setThinkingLevel(2);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), QStringLiteral("cavilo{tope=2048 abierto=si}"));
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>hola\nñ<effort=medium>(think)\n"));

        // La plantilla no lo conserva: el turno siguiente no se lo devuelve, y con más nivel hay más tope.
        chat.setThinkingLevel(3);
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3, MessageModel::ThinkingRole), QStringLiteral("cavilo{tope=6144 abierto=si}"));
        QVERIFY(!textAt(chat, 3).contains(QStringLiteral("cavilo")));
        QVERIFY(textAt(chat, 3).contains(QStringLiteral("<effort=high>")));

        // Con nivel 0 se le pide que no piense.
        chat.setThinkingLevel(0);
        chat.send(QStringLiteral("sin pensar"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 5, MessageModel::ThinkingRole).isEmpty());
        QVERIFY(textAt(chat, 5).endsWith(QStringLiteral("sin pensar\nñ")));
    }

    // Si la plantilla conserva lo razonado, se le devuelve en los turnos siguientes,
    // y también al reabrir la conversación.
    void loRazonadoVuelveSiLaPlantillaLoConserva() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const QString before = QStringLiteral("<assistant>(think)cavilo{tope=512 abierto=si}(/think)pre: ");
        qint64 id = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, {"--bos", "<bos>", "--think", "--ctx", "30000"}));
            chat.setThinkingLevel(1);
            chat.send(QStringLiteral("hola"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            chat.send(QStringLiteral("otra"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QVERIFY2(textAt(chat, 3).contains(before), qPrintable(textAt(chat, 3)));
            id = chat.currentConversation();
        }
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--think", "--ctx", "30000"}));
        chat.openConversation(id);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(chat, 5).contains(before), qPrintable(textAt(chat, 5)));
    }

    // El tope de razonamiento no se come más de un tercio del contexto.
    void elTopeDePensarCabeEnElContexto() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--think", "--ctx", "3000"}));
        chat.setThinkingLevel(3);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), QStringLiteral("cavilo{tope=1000 abierto=si}"));
    }

    // El razonamiento lo abre el propio modelo: el prompt no lo deja abierto.
    void elModeloAbreElRazonamiento() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--think-inline", "--ctx", "30000"}));
        QVERIFY(chat.canThink());
        chat.setThinkingLevel(1);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), QStringLiteral("cavilo{tope=512 abierto=no}"));
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>hola\nñ<effort=low>"));
    }

    void elNivelDePensarSeAcota() {
        ChatSession chat;
        QSignalSpy changed(&chat, &ChatSession::thinkingLevelChanged);
        chat.setThinkingLevel(9);
        QCOMPARE(chat.thinkingLevel(), 3);
        chat.setThinkingLevel(3);
        chat.setThinkingLevel(-4);
        QCOMPARE(chat.thinkingLevel(), 0);
        QCOMPARE(changed.count(), 2);
    }

    // Lo que llega del motor letra a letra no se pinta con cada letra: se
    // agrupa (unos 33 ms) y al acabar está entero.
    void seAgrupaLoQueLlega() {
        const QString reply = QStringLiteral("Una respuesta que llega letra a letra. ").repeated(6);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--reply", reply, "--drip", "1"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Generating, 5000);
        int updates = 0;
        connect(chat.messages(), &QAbstractItemModel::dataChanged, this,
                [&](const QModelIndex& from, const QModelIndex&, const QList<int>& roles) {
                    if (from.row() == 1 && (roles.isEmpty() || roles.contains(MessageModel::TextRole)))
                        ++updates;
                });
        QElapsedTimer clock;
        clock.start();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(textAt(chat, 1), reply);
        // Como mucho uno cada ~33 ms (y alguno de margen), no uno por letra.
        QVERIFY2(updates <= clock.elapsed() / 30 + 5 && updates < reply.size() / 2,
                 qPrintable(QStringLiteral("%1 repintados para %2 letras en %3 ms")
                                .arg(updates).arg(reply.size()).arg(clock.elapsed())));
    }
};

QTEST_MAIN(ChatSessionTurnTest)
#include "test_chat_session_turn.moc"
