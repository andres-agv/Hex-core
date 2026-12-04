#include <QSignalSpy>
#include <QTest>

#include "hexcore/chat_session.hpp"

using hexcore::ChatSession;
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

    // Familia sin comprobar: aunque el HNF traiga plantilla, formatea el motor.
    void conFamiliaDesconocidaFormateaElMotor() {
        ChatSession chat;
        QVERIFY(startReady(chat));
        QVERIFY(!chat.usesModelTemplate());
        QVERIFY(chat.templateNote().contains(QStringLiteral("fake")));
    }

    void sinPlantillaFormateaElMotor() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--arch", "gemma4", "--no-template"}));
        QVERIFY(!chat.usesModelTemplate());
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco: hola"));
    }

    // Familia conocida y plantilla en el HNF: el prompt lo formatea el cliente,
    // con la conversación entera en cada turno.
    void conPlantillaEnviaLaConversacionFormateada() {
        ChatSession chat;
        QVERIFY(startReady(chat, {"--arch", "gemma4"}));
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
        QVERIFY(startReady(chat, {"--arch", "gemma4"}));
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
        QVERIFY(startReady(chat, {"--arch", "gemma4"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.newConversation();
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>otra\nñ"));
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
};

QTEST_GUILESS_MAIN(ChatSessionTest)
#include "test_chat_session.moc"
