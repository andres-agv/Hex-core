#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/conversation_store.hpp"

using hexcore::ConversationStore;

class ConversationStoreTest : public QObject {
    Q_OBJECT
private slots:
    // Las fichas de compactar y lo razonado van con su conversación, y se van con ella.
    void guardaLasFichasYLoRazonado() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 one = store.createConversation("una", "m.hnf"), other = store.createConversation("otra", "m.hnf");
        const qint64 asked = store.appendMessage(one, "user", "hola");
        const qint64 answer = store.appendMessage(one, "assistant", "buenas");
        QVERIFY(store.setThinking(answer, "es un saludo"));
        QCOMPARE(store.messages(one).at(0).thinking, QString());
        QCOMPARE(store.messages(one).at(1).thinking, QStringLiteral("es un saludo"));
        QVERIFY(store.cards(one).isEmpty());
        QVERIFY(store.addCard(one, {"primera", asked, answer}));
        QVERIFY(store.addCard(one, {"segunda", answer, answer}));
        QVERIFY(store.addCard(other, {"ajena", 1, 1}));
        const auto cards = store.cards(one);
        QCOMPARE(cards.size(), 2);
        QCOMPARE(cards.last().text, QStringLiteral("segunda"));
        QCOMPARE(cards.first().upTo, asked);
        QCOMPARE(cards.first().shownAfter, answer);
        QVERIFY(cards.last().createdAt.isValid());
        store.removeConversation(one);
        QVERIFY(store.cards(one).isEmpty());
        QCOMPARE(store.cards(other).size(), 1);
    }

    void cerradoNoGuardaNada() {
        ConversationStore store;
        QVERIFY(!store.isOpen());
        QCOMPARE(store.createConversation("a", "m"), 0);
        QVERIFY(store.conversations().isEmpty());
    }

    // En disco va con WAL: guardar un mensaje no espera al disco cada vez. Y
    // una conversación se busca por su id, también la que no existe.
    void enDiscoVaConWal() {
        QTemporaryDir dir;
        const QString path = dir.filePath("conversaciones.db");
        {
            ConversationStore store;
            QVERIFY(store.open(path));
            const qint64 id = store.createConversation("una", "m");
            QCOMPARE(store.conversation(id).title, QStringLiteral("una"));
            QCOMPARE(store.conversation(id + 1).id, 0);
        }
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("mirar-wal"));
        db.setDatabaseName(path);
        QVERIFY(db.open());
        {
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("PRAGMA journal_mode")) && query.next());
            QCOMPARE(query.value(0).toString(), QStringLiteral("wal"));
        }
        db.close();
        db = {};
        QSqlDatabase::removeDatabase(QStringLiteral("mirar-wal"));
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

    // Renombrar no la sube en la lista; un título vacío no vale.
    void renombrarNoLaMueve() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 first = store.createConversation("primera", "m");
        QTest::qWait(5);
        const qint64 second = store.createConversation("segunda", "m");
        QVERIFY(store.renameConversation(first, "  Viaje   a Lisboa "));
        QCOMPARE(store.conversations().last().title, QStringLiteral("Viaje a Lisboa"));
        QCOMPARE(store.conversations().first().id, second);
        QVERIFY(!store.renameConversation(first, "   "));
        QVERIFY(!store.renameConversation(9999, "nada"));
        QCOMPARE(store.conversations().last().title, QStringLiteral("Viaje a Lisboa"));
    }

    // Una anclada va arriba aunque otras sean más nuevas, conserva su sitio al
    // escribir en las demás, y al soltarla vuelve a su fecha. Sobrevive a
    // cerrar el fichero.
    void anclarLaSubeArriba() {
        QTemporaryDir dir;
        const QString path = dir.filePath("ancladas.db");
        qint64 old = 0, middle = 0, recent = 0;
        {
            ConversationStore store;
            QVERIFY(store.open(path));
            old = store.createConversation("vieja", "m");
            QTest::qWait(5);
            middle = store.createConversation("media", "m");
            QTest::qWait(5);
            recent = store.createConversation("reciente", "m");
            QVERIFY(!store.conversations().first().pinned);
            QVERIFY(store.pinConversation(old, true));
            QVERIFY(!store.pinConversation(9999, true));
            QTest::qWait(5);
            store.appendMessage(middle, "user", "hola");
            const auto list = store.conversations();
            QCOMPARE(list.at(0).id, old);
            QVERIFY(list.at(0).pinned);
            QCOMPARE(list.at(1).id, middle);
            QCOMPARE(list.at(2).id, recent);
            // La búsqueda las da en el mismo orden.
            QCOMPARE(store.search("a").first().id, old);
        }
        ConversationStore again;
        QVERIFY(again.open(path));
        QCOMPARE(again.conversations().first().id, old);
        QVERIFY(again.pinConversation(old, false));
        QCOMPARE(again.conversations().last().id, old);
        QVERIFY(!again.conversations().last().pinned);
    }

    // Se busca en el título y en lo que se dijo, sin mayúsculas ni acentos y
    // con todas las palabras; de un mensaje sale el trozo donde está.
    void buscaEnTituloYMensajes() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 bread = store.createConversation("Receta de pan", "m");
        store.appendMessage(bread, "user", "¿Cuánta harina lleva?");
        store.appendMessage(bread, "assistant", "Unos quinientos gramos de HARINA y una pizca de sal.");
        QTest::qWait(5);
        const qint64 trip = store.createConversation("Viaje", "m");
        store.appendMessage(trip, "user", "Quiero ir a Lisboa en tren, y comer pastéis de nata en Belém.");
        QCOMPARE(store.search({}).size(), 2);
        QCOMPARE(store.search("   ").size(), 2);

        auto found = store.search("PAN");
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().id, bread);
        QVERIFY(found.first().snippet.isEmpty());   // estaba en el título

        found = store.search("belem");
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().id, trip);
        QVERIFY(found.first().snippet.contains(QStringLiteral("Belém")));

        // Todas las palabras, aunque estén en sitios distintos.
        found = store.search("harina pan");
        QCOMPARE(found.size(), 1);
        QVERIFY(store.search("harina lisboa").isEmpty());
        found = store.search("cuanta sal");
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().snippet, QStringLiteral("¿Cuánta harina lleva?"));

        // El trozo de un mensaje largo, alrededor de lo buscado.
        const qint64 longOne = store.createConversation("Largo", "m");
        store.appendMessage(longOne, "user", QString(QStringLiteral("palabra ")).repeated(30) +
                                             QStringLiteral("aguja ") + QString(QStringLiteral("final ")).repeated(30));
        found = store.search("aguja");
        QCOMPARE(found.size(), 1);
        QVERIFY(found.first().snippet.startsWith(QChar(0x2026)));
        QVERIFY(found.first().snippet.endsWith(QChar(0x2026)));
        QVERIFY(found.first().snippet.contains(QStringLiteral("aguja")));
        QVERIFY(found.first().snippet.size() < 110);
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

    void lasImagenesSeCopianUnaVez() {
        QTemporaryDir dir;
        const QString source = dir.filePath("Foto.PNG");
        QFile file(source);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("bytes de una imagen");
        file.close();

        ConversationStore store;
        QVERIFY(store.open(dir.filePath("conversaciones.db")));
        const QString name = store.importImage(source);
        QVERIFY(name.endsWith(".png"));
        QCOMPARE(store.importImage(source), name);
        QVERIFY(store.imagePath(name).startsWith(dir.filePath("attachments")));
        QFile copy(store.imagePath(name));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), QByteArray("bytes de una imagen"));
        copy.close();
        QVERIFY(store.imagePath(QString()).isEmpty());

        QString error;
        QVERIFY(store.importImage(dir.filePath("no-existe.png"), &error).isEmpty());
        QVERIFY(!error.isEmpty());

        const qint64 first = store.createConversation("una", "m");
        const qint64 second = store.createConversation("otra", "m");
        store.appendMessage(first, "user", "mira", {name});
        store.appendMessage(second, "user", "mira otra vez", {name});
        QCOMPARE(store.messages(first).first().images, QStringList{name});
        QVERIFY(store.messages(first).first().createdAt.isValid());
        // La imagen sigue mientras algún mensaje la use.
        store.removeConversation(first);
        QVERIFY(QFile::exists(store.imagePath(name)));
        store.removeConversation(second);
        QVERIFY(!QFile::exists(store.imagePath(name)));
    }

    // Un fichero de la primera versión, sin imágenes, se abre y se pone al día.
    void unFicheroDeLaVersionAnteriorSeActualiza() {
        QTemporaryDir dir;
        const QString path = dir.filePath("vieja.db");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "vieja");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec("CREATE TABLE conversations (id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL,"
                               " model TEXT NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"));
            QVERIFY(query.exec("CREATE TABLE messages (id INTEGER PRIMARY KEY AUTOINCREMENT,"
                               " conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,"
                               " role TEXT NOT NULL, text TEXT NOT NULL, note TEXT NOT NULL DEFAULT '',"
                               " in_context INTEGER NOT NULL DEFAULT 1, created_at TEXT NOT NULL)"));
            QVERIFY(query.exec("INSERT INTO conversations VALUES (1, 'de antes', 'm', '2026-12-04T10:00:00.000Z', '2026-12-04T10:00:00.000Z')"));
            QVERIFY(query.exec("INSERT INTO messages VALUES (1, 1, 'user', 'hola', '', 1, '2026-12-04T10:00:00.000Z')"));
            QVERIFY(query.exec("PRAGMA user_version = 1"));
            db.close();
        }
        QSqlDatabase::removeDatabase("vieja");

        ConversationStore store;
        QString error;
        QVERIFY2(store.open(path, &error), qPrintable(error));
        QCOMPARE(store.conversations().first().title, QStringLiteral("de antes"));
        QCOMPARE(store.messages(1).first().text, QStringLiteral("hola"));
        QVERIFY(store.messages(1).first().images.isEmpty());
        QVERIFY(store.appendMessage(1, "user", "con imágenes", {"abc.png", "def.png", "abc.png"}) > 0);
        QVERIFY(store.appendMessage(1, "assistant", "sin ellas") > 0);
        const QList<hexcore::StoredMessage> after = store.messages(1);
        QCOMPARE(after.at(after.size() - 2).images, (QStringList{"abc.png", "def.png", "abc.png"}));
        QVERIFY(after.last().images.isEmpty());
        // También documentos, que llegaron dos versiones después.
        QVERIFY(store.appendMessage(1, "user", "lee esto", {}, {{"a.pdf", "texto de a", false}}) > 0);
        QCOMPARE(store.messages(1).last().documents.size(), 1);
        // Y las herramientas de una respuesta, que llegaron tres versiones después.
        const qint64 answer = store.appendMessage(1, "assistant", "leído");
        store.setTools(answer, "[[{\"name\":\"web_search\"}]]");
        QCOMPARE(store.messages(1).last().tools, QStringLiteral("[[{\"name\":\"web_search\"}]]"));
        // Y al abrirlo otra vez ya no hay nada que actualizar.
        ConversationStore again;
        QVERIFY(again.open(path));
        QCOMPARE(again.messages(1).size(), 5);
        QVERIFY(again.messages(1).first().tools.isEmpty());
    }

    // Un fichero de la versión 3 (documentos, sin herramientas) gana la columna
    // de las herramientas y conserva lo que tenía.
    void unFicheroDeLaVersion3GanaLasHerramientas() {
        QTemporaryDir dir;
        const QString path = dir.filePath("v3.db");
        {
            ConversationStore store;
            QVERIFY(store.open(path));
            const qint64 id = store.createConversation("con web", "m");
            store.appendMessage(id, "user", "busca", {}, {{"Uno", "texto", false, "https://example.org/a"}});
            store.appendMessage(id, "assistant", "vale");
        }
        {
            // Se deja como lo dejaba la versión 3.
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "v3");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec("ALTER TABLE messages DROP COLUMN tools"));
            QVERIFY(query.exec("ALTER TABLE conversations DROP COLUMN pinned"));
            QVERIFY(query.exec("ALTER TABLE conversations DROP COLUMN mode"));
            QVERIFY(query.exec("ALTER TABLE conversations DROP COLUMN tools"));
            QVERIFY(query.exec("ALTER TABLE message_documents DROP COLUMN whole"));
            QVERIFY(query.exec("DROP TABLE desk_files"));
            QVERIFY(query.exec("PRAGMA user_version = 3"));
            db.close();
        }
        QSqlDatabase::removeDatabase("v3");

        ConversationStore store;
        QString error;
        QVERIFY2(store.open(path, &error), qPrintable(error));
        const QList<hexcore::StoredMessage> messages = store.messages(1);
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages[0].documents.first().url, QStringLiteral("https://example.org/a"));
        QVERIFY(messages[1].tools.isEmpty());
        store.setTools(messages[1].id, "[]");
        QCOMPARE(store.messages(1)[1].tools, QStringLiteral("[]"));
        // Y de paso la de anclar, de la versión 5.
        QVERIFY(store.pinConversation(1, true));
        QVERIFY(store.conversations().first().pinned);
        // Y el modo, de la 6: las de antes son de chat.
        QCOMPARE(store.conversations().first().mode, QStringLiteral("chat"));
        QCOMPARE(store.conversations(QStringLiteral("agent")).size(), 0);
    }

    // Desde las versiones 4, 5 y 6 solo se dan los pasos que faltan, y antes se
    // deja una copia del fichero como estaba.
    void unFicheroDeLaVersion4oLa5SePoneAlDia_data() {
        QTest::addColumn<int>("version");
        QTest::newRow("v4") << 4;
        QTest::newRow("v5") << 5;
        QTest::newRow("v6") << 6;
        QTest::newRow("v7") << 7;
    }
    void unFicheroDeLaVersion4oLa5SePoneAlDia() {
        QFETCH(int, version);
        QTemporaryDir dir;
        const QString path = dir.filePath("antigua.db");
        {
            ConversationStore store;
            QVERIFY(store.open(path));
            const qint64 id = store.createConversation("de antes", "m");
            store.appendMessage(id, "user", "hola", {}, {{"libro.pdf", "el principio", true}});
            store.setTools(store.appendMessage(id, "assistant", "vale"), "[]");
        }
        {
            // Se deja como lo dejaba esa versión.
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "antigua");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            if (version < 5)
                QVERIFY(query.exec("ALTER TABLE conversations DROP COLUMN pinned"));
            if (version < 6) {
                QVERIFY(query.exec("ALTER TABLE conversations DROP COLUMN mode"));
                QVERIFY(query.exec("ALTER TABLE conversations DROP COLUMN tools"));
            }
            if (version < 7)
                QVERIFY(query.exec("ALTER TABLE message_documents DROP COLUMN whole"));
            QVERIFY(query.exec("DROP TABLE desk_files"));
            QVERIFY(query.exec(QStringLiteral("PRAGMA user_version = %1").arg(version)));
            db.close();
        }
        QSqlDatabase::removeDatabase("antigua");
        const QString backup = path + QStringLiteral(".v%1.bak").arg(version);
        QVERIFY(!QFile::exists(backup));

        {
            ConversationStore store;
            QString error;
            QVERIFY2(store.open(path, &error), qPrintable(error));
            QCOMPARE(store.messages(1).size(), 2);
            QCOMPARE(store.messages(1).last().tools, QStringLiteral("[]"));
            QCOMPARE(store.conversations().first().mode, QStringLiteral("chat"));
            QVERIFY(store.pinConversation(1, true));
            QVERIFY(store.conversations().first().pinned);
            // Un documento de antes sigue con lo que se guardó de él, y uno
            // nuevo lleva también el texto entero.
            QCOMPARE(store.attachedDocuments(1).first().text, QStringLiteral("el principio"));
            if (version < 7)
                QVERIFY(store.attachedDocuments(1).first().whole.isEmpty());
            // La mesa de trabajo, de la 8.
            QVERIFY(store.setDeskFiles(1, {"C:/libro/uno.md", "C:/libro/dos.md"}));
            QCOMPARE(store.deskFiles(1), QStringList({"C:/libro/uno.md", "C:/libro/dos.md"}));
            store.appendMessage(1, "user", "otro", {}, {{"otro.pdf", "uno", true, {}, "uno dos tres"},
                                                        {"una web", "texto", false, "https://example.org/"}});
            QCOMPARE(store.attachedDocuments(1).size(), 2);
            QCOMPARE(store.attachedDocuments(1).last().whole, QStringLiteral("uno dos tres"));
        }
        // La copia es el fichero de antes: sigue en su versión.
        QVERIFY(QFile::exists(backup));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "copia");
            db.setDatabaseName(backup);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec("PRAGMA user_version") && query.next());
            QCOMPARE(query.value(0).toInt(), version);
            query.finish();
            db.close();
        }
        QSqlDatabase::removeDatabase("copia");
        // Ya al día, abrirlo otra vez no repite ningún paso ni deja otra copia.
        ConversationStore again;
        QString error;
        QVERIFY2(again.open(path, &error), qPrintable(error));
        QVERIFY(again.conversations().first().pinned);
        QCOMPARE(QDir(dir.path()).entryList({"*.bak"}).size(), 1);
    }

    // Una conversación es de chat o de agente, y cada lista enseña las suyas.
    void cadaModoTieneSusConversaciones() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 chat = store.createConversation("charla", "m");
        const qint64 agent = store.createConversation("disco lleno", "m", "agent", {"disk_usage", "find_files"});
        store.appendMessage(chat, "user", "hola disco");
        store.appendMessage(agent, "user", "mira el disco");
        QCOMPARE(store.conversations().size(), 2);
        QCOMPARE(store.conversations("chat").size(), 1);
        QCOMPARE(store.conversations("chat").first().id, chat);
        QCOMPARE(store.conversations("agent").first().id, agent);
        QCOMPARE(store.conversation(agent).mode, QStringLiteral("agent"));
        QCOMPARE(store.conversation(agent).tools, QStringList({"disk_usage", "find_files"}));
        QVERIFY(store.conversation(chat).tools.isEmpty());
        QCOMPARE(store.conversation(99).id, 0);
        // Buscar tampoco mezcla.
        QCOMPARE(store.search("disco").size(), 2);
        QCOMPARE(store.search("disco", "agent").size(), 1);
        QCOMPARE(store.search("disco", "agent").first().id, agent);
        // Las herramientas se pueden cambiar.
        QVERIFY(store.setConversationTools(agent, {"list_folder"}));
        QCOMPARE(store.conversation(agent).tools, QStringList({"list_folder"}));
        QVERIFY(!store.setConversationTools(99, {}));
    }

    // Los documentos de un mensaje: su texto se guarda entero, en su orden, y
    // se va con la conversación.
    void losDocumentosSeGuardanConSuTexto() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        const qint64 id = store.createConversation("con papeles", "m");
        QVERIFY(store.appendMessage(id, "user", "resume",
                                    {}, {{"uno.txt", "primero\ncon dos líneas", false}, {"dos.pdf", "segundo", true}}) > 0);
        QVERIFY(store.appendMessage(id, "assistant", "hecho") > 0);
        const QList<hexcore::StoredMessage> messages = store.messages(id);
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages[0].documents.size(), 2);
        QCOMPARE(messages[0].documents[0].name, QStringLiteral("uno.txt"));
        QCOMPARE(messages[0].documents[0].text, QStringLiteral("primero\ncon dos líneas"));
        QVERIFY(!messages[0].documents[0].truncated);
        QCOMPARE(messages[0].documents[1].name, QStringLiteral("dos.pdf"));
        QVERIFY(messages[0].documents[1].truncated);
        QVERIFY(messages[1].documents.isEmpty());
        store.removeConversation(id);
        QVERIFY(store.messages(id).isEmpty());
    }

    // Un mensaje entra entero o no entra, y un fallo al escribir no se pierde
    // en silencio: queda dicho por qué. (El fallo lo provoca un disparador,
    // como lo haría el disco lleno a media escritura.)
    void unMensajeEntraEnteroONoEntra() {
        QTemporaryDir dir;
        const QString path = dir.filePath("conversations.db");
        ConversationStore store;
        QVERIFY(store.open(path));
        const qint64 conversation = store.createConversation("a", "m");
        const auto sql = [&](const char* statement) {
            bool ok = false;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "aparte");
                db.setDatabaseName(path);
                ok = db.open() && QSqlQuery(db).exec(QLatin1String(statement));
            }
            QSqlDatabase::removeDatabase("aparte");
            return ok;
        };
        QVERIFY(sql("CREATE TRIGGER lleno BEFORE INSERT ON message_documents"
                    " BEGIN SELECT RAISE(ABORT, 'disco lleno'); END"));
        QCOMPARE(store.appendMessage(conversation, "user", "con un documento", {}, {{"notas.txt", "texto", false, {}}}), 0);
        QVERIFY(store.messages(conversation).isEmpty());   // ni el mensaje sin su documento
        QVERIFY(store.takeWriteError().contains(QStringLiteral("disco lleno")));
        QVERIFY(store.takeWriteError().isEmpty());   // preguntar lo deja a cero
        // Sin documentos sí entra, y añadirle uno después falla diciéndolo.
        const qint64 message = store.appendMessage(conversation, "user", "sin nada");
        QVERIFY(message > 0);
        QVERIFY(store.takeWriteError().isEmpty());
        QVERIFY(!store.addDocuments(message, {{"notas.txt", "texto", false, {}}}));
        QVERIFY(!store.takeWriteError().isEmpty());
        QVERIFY(sql("DROP TRIGGER lleno"));
        QVERIFY(sql("CREATE TRIGGER lleno BEFORE UPDATE ON messages BEGIN SELECT RAISE(ABORT, 'disco lleno'); END"));
        QVERIFY(!store.updateMessage(message, "otro texto", {}, true));
        QVERIFY(!store.setTools(message, "[]"));
        QVERIFY(store.takeWriteError().contains(QStringLiteral("disco lleno")));
        QCOMPARE(store.messages(conversation).first().text, QStringLiteral("sin nada"));
        QVERIFY(sql("DROP TRIGGER lleno"));
        QVERIFY(store.updateMessage(message, "otro texto", {}, true));
        QVERIFY(store.takeWriteError().isEmpty());
    }

    // Hex murió a media respuesta: al reabrir, ni la respuesta en blanco ni su
    // pregunta vuelven al modelo; las dos se siguen viendo. Lo demás, igual.
    void laRespuestaQueSeQuedoEnBlancoNoVuelveAlModelo() {
        QTemporaryDir dir;
        const QString path = dir.filePath("conversations.db");
        qint64 conversation = 0;
        {
            ConversationStore store;
            QVERIFY(store.open(path));
            conversation = store.createConversation("a", "m");
            store.appendMessage(conversation, "user", "uno");
            const qint64 answered = store.appendMessage(conversation, "assistant", "");
            QVERIFY(store.updateMessage(answered, "respuesta", {}, true));
            store.appendMessage(conversation, "user", "dos");
            const qint64 stopped = store.appendMessage(conversation, "assistant", "");
            QVERIFY(store.updateMessage(stopped, "", "cancelled", true));   // parada: tiene nota
            store.appendMessage(conversation, "user", "tres");
            store.appendMessage(conversation, "assistant", "");             // y aquí murió
        }
        ConversationStore store;
        QVERIFY(store.open(path));
        const QList<hexcore::StoredMessage> all = store.messages(conversation);
        QCOMPARE(all.size(), 6);
        QList<bool> sent;
        for (const hexcore::StoredMessage& m : all)
            sent.append(m.inContext);
        QCOMPARE(sent, (QList<bool>{true, true, true, true, false, false}));
        QCOMPARE(all.at(4).text, QStringLiteral("tres"));
    }
};

QTEST_GUILESS_MAIN(ConversationStoreTest)
#include "test_conversation_store.moc"
