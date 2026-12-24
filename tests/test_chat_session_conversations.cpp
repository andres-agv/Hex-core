// Conversaciones guardadas: guardar, reabrir, borrar, renombrar y buscar.
#include "chat_session_fixture.hpp"

class ChatSessionConversationsTest : public QObject {
    Q_OBJECT
private slots:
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

    // Renombrar y buscar desde la sesión: la lista se pone al día.
    void renombrarYBuscar() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat));
        chat.send(QStringLiteral("hablemos de pan"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 first = chat.currentConversation();
        chat.newConversation();
        chat.send(QStringLiteral("y ahora de trenes"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        auto* list = chat.conversations();
        const auto titleAt = [&](int row) {
            return list->data(list->index(row), hexcore::ConversationListModel::TitleRole).toString();
        };

        QVERIFY(chat.renameConversation(first, QStringLiteral("Panadería")));
        QCOMPARE(list->rowCount(), 2);
        QCOMPARE(titleAt(1), QStringLiteral("Panadería"));
        QVERIFY(!chat.renameConversation(first, QStringLiteral(" ")));

        QSignalSpy changed(&chat, &ChatSession::conversationFilterChanged);
        chat.setConversationFilter(QStringLiteral("eco trenes"));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(list->rowCount(), 1);
        QCOMPARE(titleAt(0), QStringLiteral("y ahora de trenes"));
        // Sale en el título: sin trozo. Si sale solo en un mensaje, con él.
        chat.setConversationFilter(QStringLiteral("panaderia"));
        QCOMPARE(list->rowCount(), 1);
        QVERIFY(list->data(list->index(0), hexcore::ConversationListModel::SnippetRole).toString().isEmpty());
        chat.setConversationFilter(QStringLiteral("eco: hablemos"));
        QCOMPARE(list->rowCount(), 1);
        QCOMPARE(list->data(list->index(0), hexcore::ConversationListModel::SnippetRole).toString(),
                 QStringLiteral("eco: hablemos de pan"));
        // Con el filtro puesto, un turno nuevo deja la lista filtrada.
        chat.send(QStringLiteral("más"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(list->rowCount(), 1);
        chat.setConversationFilter({});
        QCOMPARE(list->rowCount(), 2);
    }

    // En la barra se agrupan por fecha del calendario: lo de anoche es ayer.
    void elPeriodoDeUnaConversacion() {
        using L = hexcore::ConversationListModel;
        const QDateTime now(QDate(2026, 12, 8), QTime(9, 0));
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 12, 8), QTime(0, 5)), now), L::Today);
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 12, 7), QTime(23, 50)), now), L::Yesterday);
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 12, 2), QTime(12, 0)), now), L::LastWeek);
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 12, 1), QTime(12, 0)), now), L::LastWeek);
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 11, 30), QTime(12, 0)), now), L::LastMonth);
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 11, 8), QTime(12, 0)), now), L::LastMonth);
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 11, 7), QTime(12, 0)), now), L::Older);
        // Una fecha del futuro (reloj cambiado) cuenta como hoy.
        QCOMPARE(L::periodOf(QDateTime(QDate(2026, 12, 9), QTime(12, 0)), now), L::Today);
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

    // Al reabrir una conversación larga, el motor aún no la tiene y no se sabe
    // cuánto ocupa: si no deja sitio para contestar, se hace sitio antes de
    // enviarla, y el motor la lee una sola vez, no una entera y otra recortada.
    void reabrirUnaLargaHaceSitioAntes() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const QString reply = QStringLiteral("respuesta larga ").repeated(20);
        qint64 first = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "4096", "--chars-per-token", "3", "--reply", reply}));
            for (int i = 0; i < 10; ++i) {
                chat.send(QStringLiteral("mensaje %1 ").arg(i) + QStringLiteral("con relleno ").repeated(25));
                QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
            }
            first = chat.currentConversation();
        }
        QTemporaryDir dir;
        const QString log = dir.filePath("peticiones.txt");
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "1200", "--chars-per-token", "3", "--reply", reply,
                                  "--log", log}));
        chat.openConversation(first);
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 21), reply);
        QVERIFY(textAt(chat, 21, MessageModel::NoteRole).isEmpty());
        QVERIFY(chat.trimmedMessages() > 0);
        QFile requests(log);
        QVERIFY(requests.open(QIODevice::ReadOnly));
        QCOMPARE(requests.readAll().count("turno "), 1);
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

    // Si un mensaje no se puede guardar, se conversa igual y la sesión dice
    // por qué; se le pasa cuando uno vuelve a guardarse.
    void siNoSeGuardaLoDice() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(chat.saveError().isEmpty());
        // La conversación desaparece del fichero por debajo: el siguiente no entra.
        QSignalSpy changed(&chat, &ChatSession::saveErrorChanged);
        store.removeConversation(chat.currentConversation());
        chat.send(QStringLiteral("dos"));
        QVERIFY(!chat.saveError().isEmpty());
        QCOMPARE(changed.count(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).contains(QStringLiteral("dos")));   // contestó igual
        QVERIFY(!chat.saveError().isEmpty());                       // y sigue dicho al acabar
        chat.newConversation();
        chat.send(QStringLiteral("tres"));
        QVERIFY(chat.saveError().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(store.messages(chat.currentConversation()).size(), 2);
    }

    // Las instrucciones son iguales en todas las conversaciones: si formatea el
    // cliente, al cambiar de una a otra no se vacía el motor y no las relee.
    void alCambiarDeConversacionElMotorConservaLasInstrucciones() {
        QTemporaryDir dir;
        const QString log = dir.filePath("peticiones.txt");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--log", log}));
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 first = chat.currentConversation();
        chat.newConversation();
        QCOMPARE(chat.contextUsed(), 0);
        chat.send(QStringLiteral("dos"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        // De la anterior no lleva nada.
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>dos\nñ"));
        chat.openConversation(first);
        chat.send(QStringLiteral("tres"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!textAt(chat, 3).contains(QStringLiteral("dos")));
        QFile requests(log);
        QVERIFY(requests.open(QIODevice::ReadOnly));
        const QByteArray said = requests.readAll();
        QCOMPARE(said.count("turno "), 3);
        QCOMPARE(said.count("reset"), 0);
    }

    // Si formatea el motor, los turnos se apilan en él: ahí sí se vacía.
    void siFormateaElMotorAlCambiarDeConversacionSeVacia() {
        QTemporaryDir dir;
        const QString log = dir.filePath("peticiones.txt");
        ChatSession chat;
        QVERIFY(startReady(chat, {"--log", log}));
        QVERIFY(!chat.usesModelTemplate());
        chat.send(QStringLiteral("uno"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.newConversation();
        chat.send(QStringLiteral("dos"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QFile requests(log);
        QVERIFY(requests.open(QIODevice::ReadOnly));
        QCOMPARE(requests.readAll().count("reset"), 1);
    }
};

QTEST_MAIN(ChatSessionConversationsTest)
#include "test_chat_session_conversations.moc"
