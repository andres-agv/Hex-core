#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/conversation_store.hpp"

using hexcore::ConversationStore;

class ConversationStoreTest : public QObject {
    Q_OBJECT
private slots:
    void cerradoNoGuardaNada() {
        ConversationStore store;
        QVERIFY(!store.isOpen());
        QCOMPARE(store.createConversation("a", "m"), 0);
        QVERIFY(store.conversations().isEmpty());
    }

    void guardaYDevuelveEnOrden() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 id = store.createConversation(QStringLiteral("¿Qué tal?"), "gemma4");
        QVERIFY(id > 0);
        const qint64 question = store.appendMessage(id, "user", QStringLiteral("¿Qué tal, señor?\nSegunda línea"));
        const qint64 answer = store.appendMessage(id, "assistant", "");
        QVERIFY(question > 0 && answer > question);
        store.updateMessage(answer, "Bien.", "cancelled", true);

        const auto messages = store.messages(id);
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages[0].role, QStringLiteral("user"));
        QCOMPARE(messages[0].text, QStringLiteral("¿Qué tal, señor?\nSegunda línea"));
        QVERIFY(messages[0].note.isEmpty());
        QVERIFY(messages[0].inContext);
        QVERIFY(messages[0].createdAt.isValid());
        QCOMPARE(messages[1].text, QStringLiteral("Bien."));
        QCOMPARE(messages[1].note, QStringLiteral("cancelled"));
    }

    void unTurnoRechazadoQuedaFueraDelContexto() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 id = store.createConversation("t", "m");
        // Una cadena nula (QString()) también se guarda: es una respuesta aún vacía.
        const qint64 message = store.appendMessage(id, "assistant", {});
        QVERIFY(message > 0);
        store.updateMessage(message, {}, "no cabe", false);
        QVERIFY(!store.messages(id).first().inContext);
    }

    void laUltimaUsadaSaleLaPrimera() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 first = store.createConversation("primera", "m");
        QTest::qWait(5);
        const qint64 second = store.createConversation("segunda", "m");
        QCOMPARE(store.conversations().first().id, second);
        QTest::qWait(5);
        store.appendMessage(first, "user", "hola");
        const auto list = store.conversations();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.first().id, first);
        QCOMPARE(list.first().title, QStringLiteral("primera"));
    }

    void borrarSeLlevaSusMensajes() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 keep = store.createConversation("se queda", "m");
        const qint64 gone = store.createConversation("se va", "m");
        store.appendMessage(keep, "user", "uno");
        store.appendMessage(gone, "user", "dos");
        store.removeConversation(gone);
        QCOMPARE(store.conversations().size(), 1);
        QVERIFY(store.messages(gone).isEmpty());
        QCOMPARE(store.messages(keep).size(), 1);
        // Un mensaje para una conversación que ya no existe no se guarda.
        QCOMPARE(store.appendMessage(gone, "user", "tarde"), 0);
    }

    void loGuardadoSigueAhiAlReabrir() {
        QTemporaryDir dir;
        const QString path = dir.filePath("conversaciones.db");
        qint64 id = 0;
        {
            ConversationStore store;
            QVERIFY(store.open(path));
            id = store.createConversation("persistente", "m");
            store.appendMessage(id, "user", "hola");
        }
        ConversationStore again;
        QVERIFY(again.open(path));
        QCOMPARE(again.conversations().size(), 1);
        QCOMPARE(again.messages(id).first().text, QStringLiteral("hola"));
    }

    void unFicheroQueNoEsUnaBaseDeDatosDaElMotivo() {
        QTemporaryDir dir;
        const QString path = dir.filePath("roto.db");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(4096, 'x'));
        file.close();
        ConversationStore store;
        QString error;
        QVERIFY(!store.open(path, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!store.isOpen());
    }
};

QTEST_GUILESS_MAIN(ConversationStoreTest)
#include "test_conversation_store.moc"
