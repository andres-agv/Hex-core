#include <QColor>
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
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

// Una imagen de 2x3 de un solo color, en un fichero.
QString picture(const QTemporaryDir& dir, const QString& name, const QColor& colour) {
    QImage image(2, 3, QImage::Format_RGB888);
    image.fill(colour);
    const QString path = dir.filePath(name);
    return image.save(path) ? path : QString();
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

    // ---- Imágenes ----

    void unMensajeConImagen() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);

        chat.send(QStringLiteral("¿color?"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // El motor recibió los píxeles (2x3, primero rojo) y el marcador donde lo pone la plantilla.
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #ff0000}: <bos><user>(img)¿color?\nñ"));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        // La imagen queda copiada en el almacén, y es esa copia la que se enseña.
        const auto saved = store.messages(chat.currentConversation());
        QCOMPARE(saved[0].images.size(), 1);
        QVERIFY(QFile::exists(store.imagePath(saved[0].images.first())));
        QCOMPARE(chat.messages()->data(chat.messages()->index(0), MessageModel::ImagesRole).toStringList(),
                 QStringList{QUrl::fromLocalFile(store.imagePath(saved[0].images.first())).toString()});
        QVERIFY(chat.messages()->data(chat.messages()->index(1), MessageModel::ImagesRole).toStringList().isEmpty());

        // El turno siguiente reenvía la conversación con su marcador y sin adjunto:
        // el motor ya tiene esa imagen.
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).startsWith(QStringLiteral("pre: <bos><user>(img)¿color?\n<assistant>pre{2x3")));
        QVERIFY(textAt(chat, 3).endsWith(QStringLiteral("<user>sigue\nñ")));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
        QCOMPARE(failures.count(), 0);
    }

    void unaImagenSinTextoYConUrl() {
        QTemporaryDir dir;
        const QString blue = picture(dir, "azul.png", Qt::blue);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QString(), {QUrl::fromLocalFile(blue).toString()});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #0000ff}: <bos><user>(img)\nñ"));
        QCOMPARE(store.conversations().first().title, QStringLiteral("Image"));
    }

    void sinAlmacenLaImagenSeLeeDeDondeEsta() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("mira"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #ff0000}: <bos><user>(img)mira\nñ"));
        QCOMPARE(chat.messages()->data(chat.messages()->index(0), MessageModel::ImagesRole).toStringList(),
                 QStringList{QUrl::fromLocalFile(red).toString()});
    }

    void cuandoFormateaElMotorLaImagenVaConElMensaje() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat));
        QVERIFY(!chat.usesModelTemplate());
        chat.send(QStringLiteral("mira"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco{2x3 #ff0000}: mira"));
    }

    void unModeloQueNoVeNoAceptaImagenes() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--no-vision"}));
        QVERIFY(!chat.vision());
        chat.send(QStringLiteral("mira"), {red});
        QCOMPARE(chat.messages()->rowCount(), 0);
        QCOMPARE(chat.state(), ChatSession::State::Ready);
    }

    void unFicheroQueNoEsImagenDaElMotivo() {
        QTemporaryDir dir;
        const QString path = dir.filePath("notas.png");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("esto no es una imagen");
        file.close();
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("mira"), {path});
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QVERIFY(!textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        QVERIFY(!store.messages(chat.currentConversation())[0].inContext);
        // Y se puede seguir.
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>hola\nñ"));
    }

    // Varias imágenes en un mensaje: van al motor en su orden, en un solo turno.
    void variasImagenesEnUnMensaje() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        const QString blue = picture(dir, "azul.png", Qt::blue);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);

        chat.send(QStringLiteral("¿colores?"), {red, QUrl::fromLocalFile(blue).toString()});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre{2x3 #ff0000, 2x3 #0000ff}: <bos><user>(img)(img)¿colores?\nñ"));
        const auto saved = store.messages(chat.currentConversation());
        QCOMPARE(saved[0].images.size(), 2);
        QCOMPARE(chat.messages()->data(chat.messages()->index(0), MessageModel::ImagesRole).toStringList(),
                 (QStringList{QUrl::fromLocalFile(store.imagePath(saved[0].images[0])).toString(),
                              QUrl::fromLocalFile(store.imagePath(saved[0].images[1])).toString()}));

        // El turno siguiente no adjunta ninguna.
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).startsWith(QStringLiteral("pre: <bos><user>(img)(img)¿colores?\n")));
        QCOMPARE(turns.count(), 2);
        QCOMPARE(failures.count(), 0);
    }

    // Si una de las imágenes no se puede leer, el mensaje entero se rechaza y
    // las otras no se quedan colgadas en el motor.
    void siUnaDeVariasNoSeLeeNoSeEnviaNinguna() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        const QString bad = dir.filePath("notas.png");
        QFile file(bad);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("esto no es una imagen");
        file.close();
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        chat.send(QStringLiteral("mira"), {red, bad});
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QVERIFY(!textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>hola\nñ"));
        QCOMPARE(failures.count(), 0);
    }

    // Al reabrir, el motor (otro, vacío) no tiene las imágenes: el turno nuevo
    // se las adjunta todas, sin que la persona haga nada.
    void alReabrirElMotorRecuperaLasImagenes() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        const QString blue = picture(dir, "azul.png", Qt::blue);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        qint64 saved = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
            chat.send(QStringLiteral("una"), {red});
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            chat.send(QStringLiteral("otra"), {blue});
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
            saved = chat.currentConversation();
        }
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        QSignalSpy turns(&chat.runtime(), &hexcore::RuntimeClient::turnCompleted);
        chat.openConversation(saved);
        QCOMPARE(chat.messages()->rowCount(), 4);
        QCOMPARE(chat.messages()->data(chat.messages()->index(2), MessageModel::ImagesRole).toStringList().size(), 1);

        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 5), QStringLiteral(
            "pre{2x3 #ff0000, 2x3 #0000ff}: <bos><user>(img)una\n<assistant>vale\n<user>(img)otra\n<assistant>vale\n<user>sigue\nñ"));
        QVERIFY(textAt(chat, 5, MessageModel::NoteRole).isEmpty());
        // Un solo turno, con las dos imágenes adjuntas.
        QCOMPARE(turns.count(), 1);
        QCOMPARE(failures.count(), 0);
        QCOMPARE(chat.messages()->rowCount(), 6);
        QCOMPARE(store.messages(saved).size(), 6);
    }

    // Si el fichero de una imagen ya no está, el modelo se queda sin ella y la
    // conversación sigue.
    void siFaltaElFicheroDeUnaImagenSeSigueSinElla() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
        chat.send(QStringLiteral("una"), {red});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 saved = chat.currentConversation();
        QVERIFY(QFile::remove(store.imagePath(store.messages(saved)[0].images.first())));
        chat.newConversation();
        chat.openConversation(saved);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("vale"));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
    }

    // Parar antes de que el motor procese nada deja la cuenta de imágenes
    // desajustada: el motor lo dice y se rehace sola, sin error a la vista.
    void siLaCuentaDeImagenesFallaSeRehace() {
        QTemporaryDir dir;
        const QString red = picture(dir, "roja.png", Qt::red);
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QSignalSpy failures(&chat.runtime(), &hexcore::RuntimeClient::requestFailed);
        chat.send(QStringLiteral("lento"), {red});
        chat.stop();
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::NoteRole), QStringLiteral("cancelled"));
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre{2x3 #ff0000}: <bos><user>(img)lento\n<assistant>\n<user>sigue\nñ"));
        QVERIFY(textAt(chat, 3, MessageModel::NoteRole).isEmpty());
        // (Entre los fallos puede estar también la primera petición de parar, que
        // llega antes de que el turno esté activo y se repite sola.)
        int mismatches = 0;
        for (const auto& failure : failures)
            mismatches += failure.at(1).toString() == QLatin1String("image_marker_mismatch") ? 1 : 0;
        QCOMPARE(mismatches, 1);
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
    void piensaYElRazonamientoVaAparte() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--think", "--ctx", "30000"}));
        QVERIFY(chat.canThink());
        chat.setThinkingLevel(2);
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1, MessageModel::ThinkingRole), QStringLiteral("cavilo{tope=2048 abierto=si}"));
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>hola\nñ<effort=medium>(think)\n"));

        // El turno siguiente no le devuelve su razonamiento, y con más nivel hay más tope.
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

};

QTEST_GUILESS_MAIN(ChatSessionTest)
#include "test_chat_session.moc"
