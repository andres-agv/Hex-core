// Documentos: los que se adjuntan y los que crea el modelo.
#include "chat_session_fixture.hpp"

class ChatSessionDocumentsTest : public QObject {
    Q_OBJECT
private slots:
    // ---- Documentos ----

    // El texto del documento va delante del mensaje, entre marcas con su nombre;
    // en pantalla se ve lo que escribió la persona y el nombre del documento.
    void unMensajeConDocumento() {
        QTemporaryDir dir;
        const QString notes = file(dir, "notas.txt", "línea uno\r\nlínea dos\r\n");
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("resume"), {}, {notes});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 0), QStringLiteral("resume"));
        QCOMPARE(documentsAt(chat, 0).size(), 1);
        QCOMPARE(documentsAt(chat, 0).first().toMap().value("name").toString(), QStringLiteral("notas.txt"));
        QVERIFY(!documentsAt(chat, 0).first().toMap().value("truncated").toBool());
        QVERIFY(documentsAt(chat, 1).isEmpty());
        QCOMPARE(textAt(chat, 1), QStringLiteral(
            "pre: <bos><user><document name=\"notas.txt\">\nlínea uno\nlínea dos\n</document>\n\nresume\nñ"));
        // En el turno siguiente el documento sigue en la conversación.
        chat.send(QStringLiteral("¿y la segunda?"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(chat, 3).contains(QStringLiteral("línea dos\n</document>\n\nresume\n")));
        QVERIFY(textAt(chat, 3).endsWith(QStringLiteral("<user>¿y la segunda?\nñ")));
    }

    // Un PDF y un texto juntos, sin escribir nada: van en su orden, y vale con un
    // modelo que no ve y con una URL `file:`.
    void variosDocumentosSinTexto() {
        QTemporaryDir dir;
        const QString pdf = file(dir, "informe.pdf", pdfWithPages({"Pagina uno", "Pagina dos"}));
        const QString notes = file(dir, "mis notas.md", "# Hola");
        ChatSession chat;
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--no-vision"}));
        chat.send({}, {}, {QUrl::fromLocalFile(pdf).toString(), notes});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(documentsAt(chat, 0).size(), 2);
        QCOMPARE(textAt(chat, 1), QStringLiteral(
            "pre: <bos><user><document name=\"informe.pdf\">\nPagina uno\n\nPagina dos\n</document>\n\n"
            "<document name=\"mis notas.md\">\n# Hola\n</document>\n\n\nñ"));
    }

    // Cuando formatea el motor, el documento va igual, en el texto del mensaje.
    void cuandoFormateaElMotorElDocumentoVaEnElTexto() {
        QTemporaryDir dir;
        const QString notes = file(dir, "notas.txt", "apunte");
        ChatSession chat;
        QVERIFY(startReady(chat, {"--no-template"}));
        chat.send(QStringLiteral("lee"), {}, {notes});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 1), QStringLiteral("eco: <document name=\"notas.txt\">\napunte\n</document>\n\nlee"));
    }

    // Un documento que no cabe en medio contexto se recorta, y se dice: en el
    // texto que lee el modelo y en la etiqueta que ve la persona. (El runtime de
    // mentira cuenta un token por carácter y no le cabría: se mira lo guardado.)
    void unDocumentoLargoSeRecorta() {
        QTemporaryDir dir;
        const QString big = file(dir, "largo.txt", QByteArray(10000, 'a'));
        const QString small = file(dir, "corto.txt", "bbb");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        QCOMPARE(chat.contextLength(), 4096);
        chat.send(QStringLiteral("resume"), {}, {small, big});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY(!documentsAt(chat, 0).at(0).toMap().value("truncated").toBool());
        QVERIFY(documentsAt(chat, 0).at(1).toMap().value("truncated").toBool());
        const QList<hexcore::StoredDocument> saved = store.messages(chat.currentConversation())[0].documents;
        QCOMPARE(saved.size(), 2);
        QCOMPARE(saved[0].text, QStringLiteral("bbb"));
        QVERIFY(!saved[0].truncated && saved[1].truncated);
        // Medio contexto son 6144 caracteres; el corto ya gastó 3.
        QCOMPARE(saved[1].text, QString(6141, QLatin1Char('a')) + QStringLiteral(
            "\n[… the document continues: only the first 6141 of 10000 characters are included]"));
    }

    // Un documento ilegible: el mensaje se queda con el motivo y no llega al modelo.
    void unDocumentoIlegibleDaElMotivo() {
        QTemporaryDir dir;
        const QString scan = file(dir, "escaneado.pdf", pdfWithPages({""}));
        const QString notes = file(dir, "notas.txt", "apunte");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("mira"), {}, {notes, scan});
        QCOMPARE(chat.state(), ChatSession::State::Ready);
        QCOMPARE(chat.messages()->rowCount(), 2);
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).startsWith(QStringLiteral("escaneado.pdf: ")));
        QCOMPARE(documentsAt(chat, 0).size(), 2);
        QVERIFY(!store.messages(chat.currentConversation())[0].inContext);
        // Y se puede seguir: ese mensaje no vuelve al modelo.
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(textAt(chat, 3), QStringLiteral("pre: <bos><user>hola\nñ"));
    }

    // El texto del documento queda guardado: al reabrir la conversación el modelo
    // lo vuelve a leer aunque el fichero ya no exista.
    void alReabrirElDocumentoSigueAhi() {
        QTemporaryDir dir;
        const QString notes = file(dir, "notas.txt", "apunte");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--reply", "vale"}));
        chat.send({}, {}, {notes});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const qint64 saved = chat.currentConversation();
        // Sin texto, el título es el nombre del documento.
        QCOMPARE(store.conversations().first().title, QStringLiteral("notas.txt"));
        QVERIFY(QFile::remove(notes));

        ChatSession other;
        other.setStore(&store);
        QVERIFY(startReady(other, {"--bos", "<bos>"}));
        other.openConversation(saved);
        QCOMPARE(documentsAt(other, 0).first().toMap().value("name").toString(), QStringLiteral("notas.txt"));
        other.send(QStringLiteral("¿qué decía?"));
        QTRY_COMPARE_WITH_TIMEOUT(other.state(), ChatSession::State::Ready, 5000);
        QVERIFY(textAt(other, 3).startsWith(
            QStringLiteral("pre: <bos><user><document name=\"notas.txt\">\napunte\n</document>\n\n\n")));
        QVERIFY(textAt(other, 3).endsWith(QStringLiteral("<user>¿qué decía?\nñ")));
    }

    // Crear un documento no necesita la web: el modelo lo escribe en Markdown,
    // sale con la respuesta y se escribe cuando la persona lo ve o lo guarda.
    void elModeloCreaUnDocumento() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_document\",\"arguments\":{\"name\":\"Lista\",\"format\":\"xlsx\",\"content\":\"x\"}},"
            "{\"name\":\"create_document\",\"arguments\":{\"name\":\"Lista de la compra: semana\",\"format\":\"PDF\","
            "\"content\":\"# Compra\n\n- pan\n- leche\n\n| Cosa | Precio |\n|---|---|\n| pan | 1 |\n\"}}]")));
        QVERIFY(!chat.webAvailable());
        // Lo que se va diciendo que hace, y con qué icono.
        QStringList kinds;
        connect(chat.messages(), &QAbstractItemModel::dataChanged, this, [&](const QModelIndex& index) {
            const QString activity = index.data(MessageModel::ActivityRole).toString();
            if (!activity.isEmpty())
                kinds.append(index.data(MessageModel::ActivityKindRole).toString());
        });
        chat.send(QStringLiteral("hazme un pdf con la lista de la compra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.startsWith(QStringLiteral("pre: <bos>(tools)create_document;</tools><system>")), qPrintable(prompt));
        // El primer intento, mal: se le explica; el segundo, bien, con lo que lleva.
        QVERIFY(prompt.contains(QStringLiteral("Error: format must be pdf, docx, txt or md")));
        QVERIFY2(prompt.contains(QStringLiteral("The document \"Lista de la compra semana.pdf\" was created (PDF)")),
                 qPrintable(prompt));
        QVERIFY(prompt.contains(QStringLiteral("headings: Compra; 1 table; 2 list items")));
        QVERIFY(!kinds.isEmpty());
        QVERIFY2(!kinds.contains(QStringLiteral("web")), qPrintable(kinds.join(',')));
        QVariantList files = chat.messages()->data(chat.messages()->index(1), MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 1);
        QVariantMap file = files[0].toMap();
        QCOMPARE(file.value("name").toString(), QStringLiteral("Lista de la compra semana.pdf"));
        QVERIFY(file.value("document").toBool());
        QCOMPARE(file.value("format").toString(), QStringLiteral("pdf"));
        QVERIFY(file.value("url").toString().startsWith(QStringLiteral("document:")));

        // Guardarlo: se escribe donde diga, y se avisa como una descarga.
        QTemporaryDir dir;
        QSignalSpy saved(&chat, &ChatSession::sourceSaved);
        chat.saveDocument(file, QUrl::fromLocalFile(dir.filePath("compra.pdf")));
        QCOMPARE(saved.count(), 1);
        QCOMPARE(saved[0][0].toString(), file.value("url").toString());
        QCOMPARE(saved[0][2].toString(), QString());
        QFile pdf(dir.filePath("compra.pdf"));
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        QVERIFY(pdf.read(5) == "%PDF-");
        // Verlo: en una carpeta temporal, con su nombre.
        const QString preview = chat.previewDocument(file);
        QVERIFY(preview.endsWith(QStringLiteral("/Lista de la compra semana.pdf")));
        QVERIFY(QFileInfo(preview).size() > 0);

        // Al reabrir la conversación sigue ahí, igual.
        ChatSession other;
        other.setStore(&store);
        QVERIFY(startReady(other, {"--bos", "<bos>", "--tools"}));
        other.openConversation(chat.currentConversation());
        files = other.messages()->data(other.messages()->index(1), MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 1);
        QCOMPARE(files[0].toMap(), file);
    }

    // Tres intentos fallidos y no se le deja más: que diga qué pasaba.
    void losDocumentosFallidosTienenTope() {
        ChatSession chat;
        // Cada intento con otro nombre: el mismo tal cual ni se intenta.
        const QString bad = QStringLiteral("{\"name\":\"create_document\",\"arguments\":{\"name\":\"a%1\",\"format\":\"pdf\",\"content\":\"\"}}");
        QVERIFY(startReady(chat, withTools(QStringLiteral("[%1,%2,%3,%4]").arg(bad.arg(1), bad.arg(2), bad.arg(3), bad.arg(4)))));
        chat.send(QStringLiteral("hazme un pdf"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, 1);
        QCOMPARE(prompt.count(QStringLiteral("Error: create_document needs the whole document")), 3);
        QVERIFY(prompt.contains(QStringLiteral("could not be created after 3 tries")));
        QVERIFY(chat.messages()->data(chat.messages()->index(1), MessageModel::FilesRole).toList().isEmpty());
    }
};

QTEST_MAIN(ChatSessionDocumentsTest)
#include "test_chat_session_documents.moc"
