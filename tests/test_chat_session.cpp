#include <QSignalSpy>
#include <QTest>

#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"

using hexcore::ChatSession;
using hexcore::ConversationStore;
using hexcore::MessageModel;

namespace {

QString textAt(ChatSession& chat, int row, int role = MessageModel::TextRole) {
    return chat.messages()->data(chat.messages()->index(row), role).toString();
}

bool startReady(ChatSession& chat, const QStringList& extra = {}) {
    chat.start(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"), extra);
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 5000);
}

}

class ChatSessionTest : public QObject {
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

    // ---- Conversaciones guardadas ----

    void sinAlmacenNoGuardaNada() {
        ChatSession chat;
        QVERIFY(!chat.persistent());
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.currentConversation(), 0);
        QCOMPARE(chat.conversations()->rowCount(), 0);
        chat.openConversation(1);
        chat.deleteConversation(1);
        QCOMPARE(chat.messages()->rowCount(), 2);
    }

    void cadaTurnoQuedaGuardado() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(chat.persistent());
        QVERIFY(startReady(chat));
        // Sin mensajes no hay nada que guardar.
        QCOMPARE(chat.currentConversation(), 0);
        QVERIFY(store.conversations().isEmpty());

        QSignalSpy changed(&chat, &ChatSession::conversationChanged);
        chat.send(QStringLiteral("  primera línea\nsegunda  "));
        // La pregunta está en disco antes de que llegue la respuesta.
        QCOMPARE(store.messages(chat.currentConversation()).size(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(changed.count(), 1);
        const qint64 id = chat.currentConversation();
        QVERIFY(id > 0);
        QCOMPARE(store.conversations().first().title, QStringLiteral("primera línea segunda"));
        QCOMPARE(chat.conversations()->rowCount(), 1);
        QCOMPARE(chat.conversations()->data(chat.conversations()->index(0),
                                            hexcore::ConversationListModel::TitleRole).toString(),
                 QStringLiteral("primera línea segunda"));

        chat.send(QStringLiteral("lento"));
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const auto saved = store.messages(id);
        QCOMPARE(saved.size(), 4);
        QCOMPARE(saved[0].text, QStringLiteral("primera línea\nsegunda"));
        QCOMPARE(saved[1].role, QStringLiteral("assistant"));
        QCOMPARE(saved[1].text, QStringLiteral("eco: primera línea\nsegunda"));
        QCOMPARE(saved[3].note, QStringLiteral("cancelled"));
        QVERIFY(saved[3].inContext);
        // Sigue siendo la misma conversación.
        QCOMPARE(store.conversations().size(), 1);
    }

    void unTituloLargoSeAcorta() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        chat.send(QString(200, QLatin1Char('x')));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString title = store.conversations().first().title;
        QCOMPARE(title.size(), 60);
        QVERIFY(title.endsWith(QChar(0x2026)));
    }

    // Con plantilla: al reabrir, el turno siguiente lleva la conversación guardada.
    void reabrirYContinuarConPlantilla() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 first = chat.currentConversation();

        chat.newConversation();
        QCOMPARE(chat.currentConversation(), 0);
        chat.send(QStringLiteral("dos"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 second = chat.currentConversation();
        QVERIFY(second != first);
        QCOMPARE(store.conversations().size(), 2);

        chat.openConversation(first);
        QCOMPARE(chat.currentConversation(), first);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QCOMPARE(textAt(chat, 0), QStringLiteral("uno"));
        QCOMPARE(textAt(chat, 1), QStringLiteral("vale"));
        QCOMPARE(chat.contextUsed(), 0);
    }

    void reabrirEnviaLoGuardadoAlModelo() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        qint64 first = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
            chat.send(QStringLiteral("uno"));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            first = chat.currentConversation();
        }
        // Otra sesión, otro motor: como al cerrar el programa y volver a abrirlo.
        ChatSession chat;
        chat.setStore(&store);
        QCOMPARE(chat.conversations()->rowCount(), 1);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.openConversation(first);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>uno\n<assistant>vale\n<user>sigue\nñ"));
        QCOMPARE(store.messages(first).size(), 4);
    }

    // Cuando formatea el motor no hay prompt que reenviar: se vacía el KV y se le
    // da la conversación entera una vez; después, otra vez solo el mensaje nuevo.
    void reabrirYContinuarCuandoFormateaElMotor() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 first = chat.currentConversation();
        chat.newConversation();
        chat.send(QStringLiteral("dos"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const int usedByTwo = chat.contextUsed();

        chat.openConversation(first);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("eco[3]: sigue"));
        // El KV se vació antes: no arrastra la otra conversación.
        QCOMPARE(chat.contextUsed(), int(qstrlen("uno") + qstrlen("eco: uno") + qstrlen("sigue") + qstrlen("eco[3]: sigue")));
        QVERIFY(usedByTwo > 0);
        chat.send(QStringLiteral("más"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 5), QStringLiteral("eco: más"));
    }

    // Un turno que el modelo rechazó se ve al reabrir, pero no se le vuelve a enviar.
    void unTurnoRechazadoNoVuelveAlModelo() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "300", "--reply", "vale"}));
        chat.send(QString(400, QLatin1Char('c')));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 id = chat.currentConversation();
        const auto saved = store.messages(id);
        QCOMPARE(saved.size(), 2);
        QVERIFY(!saved[0].inContext);
        QVERIFY(!saved[1].inContext);
        QVERIFY(saved[1].note.contains(QStringLiteral("no cabe")));

        chat.newConversation();
        chat.openConversation(id);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).contains(QStringLiteral("no cabe")));
        chat.send(QStringLiteral("corto"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("vale"));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
    }

    void borrarLaQueEstaEnPantallaLaVacia() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 first = chat.currentConversation();
        chat.newConversation();
        chat.send(QStringLiteral("dos"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 second = chat.currentConversation();

        // Borrar otra no toca la que está en pantalla.
        chat.deleteConversation(first);
        QCOMPARE(chat.currentConversation(), second);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QCOMPARE(chat.conversations()->rowCount(), 1);

        // Mientras responde no se borra la que está en curso.
        chat.send(QStringLiteral("lento"));
        chat.deleteConversation(second);
        QCOMPARE(store.conversations().size(), 1);
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);

        chat.deleteConversation(second);
        QCOMPARE(chat.currentConversation(), 0);
        QCOMPARE(chat.messages()->rowCount(), 0);
        QVERIFY(store.conversations().isEmpty());
        // Y se puede seguir: el siguiente mensaje abre una conversación nueva.
        chat.send(QStringLiteral("tres"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco: tres"));
        QCOMPARE(store.conversations().size(), 1);
    }

    // Una conversación guardada se puede leer sin motor.
    void seLeeSinMotor() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 id = store.createConversation("vieja", "fake");
        store.appendMessage(id, "user", "hola");
        store.updateMessage(store.appendMessage(id, "assistant", ""), "qué tal", "", true);
        ChatSession chat;
        chat.setStore(&store);
        chat.openConversation(id);
        QCOMPARE(chat.messages()->rowCount(), 2);
        // Y al arrancar el motor después, se continúa.
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("eco[3]: sigue"));
    }

    // El recorte también vale cuando formatea el motor: se le reenvía lo que queda.
    void recortaTambienCuandoFormateaElMotor() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--ctx", "300", "--reply", "vale"}));
        QVERIFY(!chat.usesModelTemplate());
        for (int i = 0; i < 12; ++i) {
            chat.send(QStringLiteral("mensaje %1 con algo de relleno detrás").arg(i, 2));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QCOMPARE(textAt(chat, 2 * i + 1), QStringLiteral("vale"));
            QVERIFY(textAt(chat, 2 * i + 1, MessageModel::NoteRole).isEmpty());
            QVERIFY(chat.contextUsed() < 300);
        }
        QVERIFY(chat.trimmedMessages() > 0);
    }

    // Si el motor muere a media respuesta y se vuelve a arrancar, la conversación sigue.
    void trasMorirElMotorSeContinua() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.send(QStringLiteral("lento"));
        chat.runtime().send({{"type", "shutdown"}});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Failed, 5000);
        // El turno perdido queda anotado y fuera de lo que se envía.
        const auto saved = store.messages(chat.currentConversation());
        QCOMPARE(saved.size(), 4);
        QVERIFY(!saved[3].note.isEmpty());
        QVERIFY(!saved[2].inContext);

        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 5), QStringLiteral("eco[3]: sigue"));
    }
};

QTEST_GUILESS_MAIN(ChatSessionTest)
#include "test_chat_session.moc"
