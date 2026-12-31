// Documentos: los que se adjuntan y los que crea el modelo.
#include "chat_session_fixture.hpp"

#include <QJsonArray>
#include <QJsonDocument>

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
        QVERIFY2(textAt(chat, 1).startsWith(QStringLiteral(
            "pre: <bos><user><document name=\"informe.pdf\">\nPagina uno\n\nPagina dos\n</document>\n\n"
            "<document name=\"mis notas.md\">\n# Hola\n</document>\n\n(The person attached this without writing anything.")),
                 qPrintable(textAt(chat, 1)));
        // Es solo para el modelo: en pantalla no hay nada escrito.
        QCOMPARE(textAt(chat, 0), QString());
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

    // Lo que no cupo se sigue leyendo, sin volver a pedir el documento: por
    // donde iba, por otro sitio o buscando dentro; también al reabrir.
    void loQueNoCupoSeSigueLeyendo() {
        QTemporaryDir dir;
        QString book;
        for (int i = 0; i < 4000; ++i)
            book += QStringLiteral("linea numero %1 del manual\n").arg(i, 5, 10, QLatin1Char('0'));
        book.replace(QStringLiteral("linea numero 03000 del manual"), QStringLiteral("Los gráficos de alta resolución usan HGR"));
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        // El contexto con el que pasó de verdad, con un manual de 900.000 caracteres.
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "8192", "--chars-per-token", "4", "--tools", "--reply", "hecho", "--calls",
                                  "[{\"name\":\"read_document\",\"arguments\":{}},{\"name\":\"read_document\",\"arguments\":{}},"
                                  "{\"name\":\"read_document\",\"arguments\":{\"search\":\"graficos de ALTA resolucion\"}},"
                                  "{\"name\":\"read_document\",\"arguments\":{\"from\":0}}]"}));
        // Corto, cabe entero: no hay nada que seguir leyendo.
        chat.send(QStringLiteral("mira"), {}, {file(dir, "corto.txt", "apunte")});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 20000);
        QList<hexcore::StoredMessage> saved = store.messages(chat.currentConversation());
        QVERIFY2(saved.last().tools.contains(QStringLiteral("no attached document")), qPrintable(saved.last().tools.left(400)));
        QCOMPARE(saved.last().text, QStringLiteral("hecho"));

        chat.newConversation();
        const QString path = file(dir, "manual.txt", book.repeated(8).toUtf8());
        chat.send(QStringLiteral("¿puedes leer más?"), {}, {path});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 30000);
        const qint64 conversation = chat.currentConversation();
        saved = store.messages(conversation);
        QVERIFY(saved.first().documents.first().text.endsWith(QStringLiteral("characters are included; read_document reads the rest]")));
        QVERIFY(saved.first().documents.first().whole.isEmpty());   // un libro no se trae con los mensajes
        QCOMPARE(store.attachedDocuments(conversation).first().whole, book.repeated(8).trimmed());
        const QJsonArray calls = QJsonDocument::fromJson(saved.last().tools.toUtf8()).array();
        QStringList results;
        QList<double> next;
        for (const QJsonValue& round : calls)
            for (const QJsonValue& call : round.toArray()) {
                results.append(call["result"].toString());
                next.append(call["reading"]["next"].toDouble());
            }
        QCOMPARE(results.size(), 4);
        // Sigue donde se quedó, y la misma llamada otra vez da lo siguiente.
        QVERIFY2(results[0].contains(QStringLiteral("characters 12288 to ")), qPrintable(results[0].left(200)));
        QVERIFY(next[0] > 12288 + 2000 && next[1] > next[0]);
        QVERIFY2(results[1].contains(QStringLiteral("characters %1 to %2").arg(qint64(next[0])).arg(qint64(next[1]))),
                 qPrintable(results[1].left(200)));
        // Busca sin acentos ni mayúsculas y da el trozo de verdad.
        QVERIFY2(results[2].contains(QStringLiteral("Los gráficos de alta resolución usan HGR")), qPrintable(results[2].left(600)));
        QVERIFY(results[2].size() < 8000);
        // Desde donde se le diga.
        QVERIFY(results[3].contains(QStringLiteral("characters 0 to ")));
        QVERIFY(results[3].contains(QStringLiteral("linea numero 00000 del manual")));

        // Al reabrir, por donde iba (la última lectura), aunque el fichero ya no esté.
        QVERIFY(QFile::remove(path));
        ChatSession other;
        other.setStore(&store);
        QVERIFY(startReady(other, {"--bos", "<bos>", "--ctx", "8192", "--chars-per-token", "4", "--tools", "--reply", "hecho", "--calls",
                                   "[{\"name\":\"read_document\",\"arguments\":{}}]"}));
        other.openConversation(conversation);
        other.send(QStringLiteral("sigue"));
        QTRY_COMPARE_WITH_TIMEOUT(other.state(), ChatSession::State::Ready, 30000);
        const QString tools = store.messages(conversation).last().tools;
        QVERIFY2(tools.contains(QStringLiteral("characters %1 to ").arg(qint64(next[3]))), qPrintable(tools.left(400)));
    }

    // A mano, con un documento de verdad: HEXCORE_BOOK=<fichero> y
    // HEXCORE_SEARCH=<palabras> escriben lo que vería el modelo al buscar.
    void unLibroDeVerdad() {
        const QString book = qEnvironmentVariable("HEXCORE_BOOK"), words = qEnvironmentVariable("HEXCORE_SEARCH");
        if (book.isEmpty() || words.isEmpty())
            QSKIP("sin HEXCORE_BOOK y HEXCORE_SEARCH");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        const QJsonArray calls{QJsonObject{{"name", "read_document"}, {"arguments", QJsonObject{{"search", words}}}},
                               QJsonObject{{"name", "read_document"}, {"arguments", QJsonObject{}}}};
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "8192", "--chars-per-token", "4", "--tools", "--reply", "hecho",
                                  "--calls", QString::fromUtf8(QJsonDocument(calls).toJson(QJsonDocument::Compact))}));
        chat.send(QStringLiteral("busca"), {}, {book});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QJsonArray rounds = QJsonDocument::fromJson(store.messages(chat.currentConversation()).last().tools.toUtf8()).array();
        for (const QJsonValue& round : rounds)
            for (const QJsonValue& call : round.toArray())
                qInfo().noquote() << call["ms"].toInt() << "ms\n" << call["result"].toString().left(5000);
        QCOMPARE(rounds.size(), 2);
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
            QStringLiteral("pre: <bos><user><document name=\"notas.txt\">\napunte\n</document>\n\n(The person attached this without")));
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
            "[{\"name\":\"create_document\",\"arguments\":{\"name\":\"Lista\",\"format\":\"pptx\",\"content\":\"x\"}},"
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
        QVERIFY2(prompt.startsWith(QStringLiteral("pre: <bos>(tools)update_plan;create_document;create_zip;to_desk;desk_read;desk_edit;desk_write;desk_create;</tools><system>")), qPrintable(prompt));
        // El primer intento, mal: se le explica; el segundo, bien, con lo que lleva.
        QVERIFY(prompt.contains(QStringLiteral("Error: format must be pdf, docx, xlsx, txt or md")));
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

    // Un fichero de código, con su extensión aunque el modelo diga txt, y tal cual.
    void elModeloCreaUnFicheroDeCodigo() {
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(
            "[{\"name\":\"create_document\",\"arguments\":{\"name\":\"main.cpp\",\"format\":\"txt\","
            "\"content\":\"```cpp\\n#include <cstdio>\\n# if 1\\nint main() {}\\n# endif\\n```\"}}]")));
        chat.send(QStringLiteral("hazme un programa"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("\"main.cpp\" was created (saved exactly as you wrote it)")),
                 qPrintable(textAt(chat, 1)));
        const QVariantList files = chat.messages()->index(1).data(MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 1);
        QCOMPARE(files[0].toMap().value("name").toString(), QStringLiteral("main.cpp"));
        QFile made(chat.previewDocument(files[0].toMap()));
        QVERIFY(made.fileName().endsWith(QStringLiteral("/main.cpp")));
        QVERIFY(made.open(QIODevice::ReadOnly));
        QCOMPARE(made.readAll(), QByteArray("#include <cstdio>\n# if 1\nint main() {}\n# endif\n"));
    }

    // Una celda que se resta a sí misma: se le dice al modelo, y el corregido sustituye al otro.
    void unExcelConUnaFormulaMalaSeCorrige() {
        ChatSession chat;
        const QString made = QStringLiteral("{\"name\":\"create_document\",\"arguments\":{\"name\":\"gastos\",\"format\":\"xlsx\","
                                            "\"content\":\"| Qué | Enero |\\n|---|---|\\n| Nómina | 2000 |\\n| Alquiler | 800 |\\n| SALDO | %1 |\"}}");
        QVERIFY(startReady(chat, withTools(QStringLiteral("[%1,%2]").arg(made.arg("=B3-B4"), made.arg("=B2-B3")))));
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        chat.setStore(&store);
        chat.send(QStringLiteral("hazme un excel"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("\"gastos.xlsx\" is not finished")) && prompt.contains(QStringLiteral("B4 (=B3-B4)")) &&
                     prompt.contains(QStringLiteral("3 Alquiler, 4 SALDO")), qPrintable(prompt));
        const QVariantList files = chat.messages()->index(1).data(MessageModel::FilesRole).toList();
        QCOMPARE(files.size(), 1);
        QVERIFY(files[0].toMap().value("content").toString().contains(QStringLiteral("=B2-B3")));
        chat.openConversation(chat.currentConversation());
        QCOMPARE(chat.messages()->index(1).data(MessageModel::FilesRole).toList(), files);
    }

    // A la tercera se queda como está, diciendo qué hay que mirar.
    void unExcelQueNoSabeCorregirSaleIgual() {
        ChatSession chat;
        const QString made = QStringLiteral("{\"name\":\"create_document\",\"arguments\":{\"name\":\"gastos%1\",\"format\":\"xlsx\","
                                            "\"content\":\"| Qué | Enero |\\n|---|---|\\n| SALDO | =B2 |\"}}");
        QVERIFY(startReady(chat, withTools(QStringLiteral("[%1,%2,%3]").arg(made.arg(QString()), QString(made).arg(QString()).replace("=B2", "=B2+1"), QString(made).arg(QString()).replace("=B2", "=B2+2")))));
        chat.send(QStringLiteral("hazme un excel"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        const QString prompt = textAt(chat, 1);
        QCOMPARE(prompt.count(QStringLiteral("is not finished")), 2);
        QVERIFY2(prompt.contains(QStringLiteral("\"gastos.xlsx\" was created")) &&
                     prompt.contains(QStringLiteral("But these formulas are still wrong")), qPrintable(prompt));
        QCOMPARE(chat.messages()->index(1).data(MessageModel::FilesRole).toList().size(), 1);
        // Repetido tal cual, al segundo: no lo sabe corregir.
        ChatSession same;
        QVERIFY(startReady(same, withTools(QStringLiteral("[%1,%1]").arg(made.arg(QString())))));
        same.send(QStringLiteral("hazme un excel"));
        QTRY_COMPARE_WITH_TIMEOUT(same.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(same, 1).contains(QStringLiteral("But these formulas are still wrong")), qPrintable(textAt(same, 1)));
        QCOMPARE(same.messages()->index(1).data(MessageModel::FilesRole).toList().size(), 1);
    }

    // Con un modelo de verdad (HEXCORE_RUNTIME y HEXCORE_MODEL): enseña lo que crea.
    void unExcelConUnModeloDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME"), model = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("solo con HEXCORE_RUNTIME y HEXCORE_MODEL");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.start(runtime, model, {"--ctx", "16000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        for (int i = 0; i < qMax(1, qEnvironmentVariableIntValue("HEXCORE_TIMES")); ++i) {
            chat.newConversation();
            chat.send(QStringLiteral("Hazme un Excel de muestra con el presupuesto de enero a marzo: nómina, alquiler, comida, transporte y ocio, "
                                     "el total de gastos y el saldo de cada mes. En otra hoja, «Ingresos y gastos», y en otra, la media de gastos."));
            QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 200000);
            for (const hexcore::StoredMessage& m : store.messages(chat.currentConversation()))
                if (!m.tools.isEmpty())
                    qInfo().noquote() << i + 1 << QString(m.tools).replace("\\n", "\n").left(9000);
            qInfo().noquote() << i + 1 << "CONTESTA:" << textAt(chat, chat.messages()->rowCount() - 1);
            QVERIFY(!chat.messages()->index(chat.messages()->rowCount() - 1).data(MessageModel::FilesRole).toList().isEmpty());
        }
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
