// El enganche de la memoria (`MemoryHooks`) y el orden del sistema.
#include "chat_session_fixture.hpp"

class ChatSessionMemoryTest : public QObject {
    Q_OBJECT
private slots:
    // --- Memoria (fase 0: solo el enganche) ---

    // Sin memoria el prompt es el de siempre: lo comprueban las otras pruebas
    // de ChatSession, que no ponen ninguna. Con memoria, su bloque va como sistema.
    void conMemoriaElBloqueVaComoSistema() {
        FakeMemory memory;
        memory.block = QStringLiteral("MEM-1");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><system>MEM-1\n<user>hola\nñ"));
        QCOMPARE(memory.asked, 1);
        QCOMPARE(memory.askedFor, qint64(0));  // sin almacén, la conversación no tiene id
        QVERIFY(memory.contextTokens > 0);
    }

    void unBloqueVacioNoPoneSistema() {
        FakeMemory memory;
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><user>hola\nñ"));
    }

    // El bloque se congela durante la conversación (el prefijo del KV no cambia)
    // y se vuelve a pedir en la siguiente.
    void elBloqueSeCongelaPorConversacion() {
        FakeMemory memory;
        memory.block = QStringLiteral("MEM-1");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        memory.block = QStringLiteral("MEM-2");
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(chat, 3).startsWith(QStringLiteral("pre: <bos><system>MEM-1\n<user>hola\n")),
                 qPrintable(textAt(chat, 3)));
        QCOMPARE(memory.asked, 1);
        // Todo el prefijo se reaprovecha: el sistema no cambió.
        QVERIFY(chat.lastPrefillReused() > 0);

        chat.newConversation();
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><system>MEM-2\n<user>otra\nñ"));
        QCOMPARE(memory.asked, 2);
    }

    // Pidió recordar algo y el modelo quiere crear un documento con ello: Hex
    // no lo crea, se lo dice, y no sale entre las herramientas usadas. El
    // prompt no cambia (la herramienta sigue declarada).
    void unDocumentoParaRecordarNoSeCrea() {
        FakeMemory memory;
        memory.keeps = true;
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_document\",\"arguments\":{\"name\":\"Perro\",\"format\":\"txt\","
            "\"content\":\"Byte\"}}]")));
        chat.send(QStringLiteral("recuerda que mi perro se llama Byte"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.startsWith(QStringLiteral("pre: <bos>(tools)update_plan;create_document;create_zip;to_desk;desk_read;desk_edit;desk_write;desk_create;</tools><system>")), qPrintable(prompt));
        QVERIFY2(prompt.contains(QStringLiteral("Not created: Hex's memory keeps what the person asked you to remember")),
                 qPrintable(prompt));
        QCOMPARE(memory.checked, QStringList{QStringLiteral("recuerda que mi perro se llama Byte")});
        QVERIFY(chat.messages()->index(1).data(MessageModel::FilesRole).toList().isEmpty());
        QVERIFY(chat.messages()->index(1).data(MessageModel::ToolsUsedRole).toList().isEmpty());

        // Si la memoria no se lo queda, se crea como siempre.
        memory.keeps = false;
        chat.newConversation();
        chat.send(QStringLiteral("hazme un txt con el nombre de mi perro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(chat.messages()->index(1).data(MessageModel::FilesRole).toList().size(), 1);
    }

    // Con herramientas, la memoria va delante de sus instrucciones, en el mismo
    // mensaje de sistema.
    void laMemoriaVaDelanteDeLasHerramientas() {
        FakeMemory memory;
        memory.block = QStringLiteral("MEM-1");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, withTools(QStringLiteral("[]"))));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(chat, 1).startsWith(QStringLiteral(
                     "pre: <bos>(tools)update_plan;create_document;create_zip;to_desk;desk_read;desk_edit;desk_write;desk_create;</tools><system>MEM-1\n\nYou are an assistant")),
                 qPrintable(textAt(chat, 1)));
    }

    // La nota de la memoria va al final, detrás de las instrucciones de las herramientas.
    void laNotaDeLaMemoriaVaDetrasDeLasHerramientas() {
        FakeMemory memory;
        memory.block = QStringLiteral("MEM-1");
        memory.note = QStringLiteral("NOTA-FIN");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, withTools(QStringLiteral("[]"))));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("\n\nNOTA-FIN\n<user>hola")), qPrintable(prompt));
        QVERIFY(prompt.indexOf(QStringLiteral("You are an assistant")) < prompt.indexOf(QStringLiteral("NOTA-FIN")));
    }

    // Cuando formatea el motor no hay mensaje de sistema que poner: ni se pide.
    void laPersonalidadVaDelanteDeLaMemoria() {
        FakeMemory memory;
        memory.block = QStringLiteral("MEM-1");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        chat.setPersonality(QStringLiteral("SOY-HEX"));
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><system>SOY-HEX\n\nMEM-1\n<user>hola\nñ"));
    }

    // Cambiarla a media conversación no toca el prefijo: vale desde la siguiente.
    void laPersonalidadSeCongelaPorConversacion() {
        ChatSession chat;
        chat.setPersonality(QStringLiteral("UNO"));
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        chat.setPersonality(QStringLiteral("DOS"));
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).startsWith(QStringLiteral("pre: <bos><system>UNO\n")));
        chat.newConversation();
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><system>DOS\n<user>hola\nñ"));
    }

    void sinPlantillaNoHayMemoria() {
        FakeMemory memory;
        memory.block = QStringLiteral("MEM-1");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--no-template"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco: hola"));
        QCOMPARE(memory.asked, 0);
    }

    // Cada turno guardado se le cuenta, con el mensaje de la persona; uno
    // rechazado o sin almacén, no.
    void laMemoriaSeEnteraDeCadaTurnoGuardado() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        FakeMemory memory;
        ChatSession chat;
        chat.setStore(&store);
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("mi perro se llama Byte"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 id = chat.currentConversation();
        QCOMPARE(memory.saved.size(), 1);
        QCOMPARE(memory.saved.first().first, id);
        QCOMPARE(memory.saved.first().second, store.messages(id).first().id);

        ChatSession loose;
        FakeMemory other;
        loose.setMemoryHooks(&other);
        QVERIFY(startReady(loose, {"--bos", "<bos>"}));
        loose.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(loose.state(), ChatSession::State::Ready, 5000);
        QVERIFY(other.saved.isEmpty());
    }

    // Lo que viene al caso va con el mensaje, no en el sistema, y se queda con
    // él. La memoria sabe qué tiene delante el modelo: el bloque, desde el primer
    // mensaje, y lo que ya se le puso.
    void loQueVieneAlCasoVaConElMensaje() {
        FakeMemory memory;
        memory.block = QStringLiteral("MEM-1");
        memory.matching = QStringLiteral("NOTA-A");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("pre: <bos><system>MEM-1\n<user>hola\n\nNOTA-A\nñ"));
        QCOMPARE(textAt(chat, 0), QStringLiteral("hola"));   // en pantalla no sale
        QVERIFY(memory.shown.first().contains(QStringLiteral("MEM-1")));
        QVERIFY(!memory.shown.first().contains(QStringLiteral("NOTA-A")));
        memory.matching.clear();
        chat.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(chat, 3).startsWith(QStringLiteral("pre: <bos><system>MEM-1\n<user>hola\n\nNOTA-A\n")),
                 qPrintable(textAt(chat, 3)));
        QVERIFY(textAt(chat, 3).endsWith(QStringLiteral("<user>sigue\nñ")));
        QVERIFY(memory.shown.last().contains(QStringLiteral("NOTA-A")));
        QCOMPARE(memory.asked, 1);
    }

    // Si pide olvidar algo, solo va eso.
    void siPideOlvidarNoSeLeTraeNada() {
        FakeMemory memory;
        memory.told = QStringLiteral("OLVIDADO");
        memory.matching = QStringLiteral("NOTA-A");
        ChatSession chat;
        chat.setMemoryHooks(&memory);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("olvida lo de mi perro"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("OLVIDADO")));
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("NOTA-A")));
        QVERIFY(memory.shown.isEmpty());
    }
};

QTEST_MAIN(ChatSessionMemoryTest)
#include "test_chat_session_memory.moc"
