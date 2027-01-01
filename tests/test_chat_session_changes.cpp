// Las herramientas del agente que cambian cosas en el disco además de la
// papelera: vaciarla, mover y crear carpetas. Todas preguntan antes.
#include "chat_session_fixture.hpp"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QScopeGuard>
#include <QStorageInfo>
#include <QThread>

#include <atomic>
#include <memory>

#include "hexcore/disk_change_tools.hpp"
#include "hexcore/trash_tool.hpp"

using hexcore::BinEmptier;
using hexcore::ItemMover;

namespace {

QString callsJson(const QString& name, const QJsonObject& arguments) {
    return QString::fromUtf8(QJsonDocument(QJsonArray{QJsonObject{{"name", name}, {"arguments", arguments}}})
                                 .toJson(QJsonDocument::Compact));
}

bool write(const QString& path, const QByteArray& content) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(content) == content.size();
}

QByteArray read(const QString& path) {
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray("(no se pudo leer)");
}

// Una sesión de agente con esas herramientas y esa única llamada preparada.
bool agent(ChatSession& chat, const QStringList& tools, const QString& name, const QJsonObject& arguments) {
    chat.setMode(QStringLiteral("agent"));
    chat.setAgentTools(tools);
    return startReady(chat, withTools(callsJson(name, arguments)));
}

// Manda el mensaje y espera a que la herramienta pregunte.
bool asks(ChatSession& chat) {
    chat.send(QStringLiteral("hazlo"));
    return QTest::qWaitFor([&] { return !chat.permission().isEmpty(); }, 10000);
}

bool ends(ChatSession& chat) {
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000);
}

}

class ChatSessionChangesTest : public QObject {
    Q_OBJECT
private slots:
    // Mover a una carpeta que aún no existe: se pregunta con la lista y, con
    // el sí, cambia de sitio con todo lo de dentro.
    void mueveConPermiso() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("video.mp4"), QByteArray(2 * 1024 * 1024, 'v')));
        QVERIFY(write(dir.filePath("fotos/una.jpg"), "foto uno"));
        QVERIFY(write(dir.filePath("fotos/2024/otra.jpg"), "foto dos"));
        const QString to = dir.filePath("ordenado/medios");
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "move"}, "move_items",
                      {{"paths", QJsonArray{dir.filePath("video.mp4"), dir.filePath("fotos")}}, {"to", to}}));
        QVERIFY(asks(chat));
        const QVariantMap asked = chat.permission();
        QCOMPARE(asked.value("tool").toString(), QStringLiteral("move"));
        QCOMPARE(asked.value("title").toString(), QStringLiteral("Move this?"));
        QCOMPARE(asked.value("text").toString(),
                 QStringLiteral("The agent wants to move this to %1, a folder that will be created.").arg(QDir::toNativeSeparators(to)));
        QCOMPARE(asked.value("accept").toString(), QStringLiteral("Move"));
        QVERIFY(!asked.value("permanent").toBool());
        QCOMPARE(asked.value("items").toList().size(), 2);
        QCOMPARE(asked.value("items").toList().at(1).toMap().value("files").toInt(), 2);
        QCOMPARE(asked.value("total").toString(), QStringLiteral("2.0 MB"));
        // Sin el sí no se ha tocado nada, ni creado la carpeta.
        QVERIFY(QFile::exists(dir.filePath("video.mp4")) && !QFileInfo::exists(to));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QVERIFY(!QFileInfo::exists(dir.filePath("video.mp4")) && !QFileInfo::exists(dir.filePath("fotos")));
        QCOMPARE(QFileInfo(to + "/video.mp4").size(), 2 * 1024 * 1024);
        QCOMPARE(read(to + "/fotos/2024/otra.jpg"), QByteArray("foto dos"));
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("(tool_response)Moved (2), now at:\n%1\n%2")
                                     .arg(QDir::toNativeSeparators(to + "/video.mp4"), QDir::toNativeSeparators(to + "/fotos"))),
                 qPrintable(prompt));
        QVERIFY(prompt.contains(QStringLiteral("move_items takes everything in one call")));
    }

    // Con el no, nada cambia.
    void sinPermisoNoMueve() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "a") && QDir(dir.path()).mkpath("destino"));
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "move"}, "move_items",
                      {{"paths", QJsonArray{dir.filePath("a.txt")}}, {"to", dir.filePath("destino")}}));
        QVERIFY(asks(chat));
        // La carpeta ya existe: lo que se dice es que no se pisa nada.
        QVERIFY(chat.permission().value("text").toString().endsWith(QStringLiteral("Nothing there is overwritten.")));
        chat.answerPermission(false);
        QVERIFY(ends(chat));
        QVERIFY(QFile::exists(dir.filePath("a.txt")) && !QFile::exists(dir.filePath("destino/a.txt")));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("Nothing was changed: the person did not allow it")),
                 qPrintable(textAt(chat, 1)));
    }

    // Lo que no se puede mover se dice sin preguntar, y entonces no se mueve
    // nada de esa llamada: pisar algo, meter una carpeta en sí misma, lo que
    // ya está ahí, lo que no se debe tocar y las carpetas del sistema.
    void loQueNoSePuedeMoverNiSePregunta_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("to");
        QTest::addColumn<QString>("why");
        QTest::newRow("pisaria") << "a.txt" << "destino" << "the destination already has something called a.txt";
        QTest::newRow("dentro de si") << "carpeta" << "carpeta/dentro" << "the destination is inside it";
        QTest::newRow("ya esta") << "destino/a.txt" << "destino" << "it is already in that folder";
        QTest::newRow("no existe") << "nada.txt" << "destino" << "it does not exist";
        QTest::newRow("la carpeta personal") << "~" << "destino" << "nothing was moved";
        QTest::newRow("al sistema") << "a.txt" << "!sistema" << "inside the operating system's folders";
    }
    void loQueNoSePuedeMoverNiSePregunta() {
        QFETCH(QString, what);
        QFETCH(QString, to);
        QFETCH(QString, why);
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "nuevo") && write(dir.filePath("destino/a.txt"), "el de antes"));
        QVERIFY(write(dir.filePath("otro.txt"), "otro") && QDir(dir.path()).mkpath("carpeta"));
#ifdef Q_OS_WIN
        const QString system = qEnvironmentVariable("SystemRoot") + "/Temp/hexcore";
#else
        const QString system = QStringLiteral("/usr/hexcore");
#endif
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "move"}, "move_items",
                      {{"paths", QJsonArray{dir.filePath("otro.txt"), what == "~" ? QDir::homePath() : dir.filePath(what)}},
                       {"to", to == "!sistema" ? system : dir.filePath(to)}}));
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        chat.send(QStringLiteral("hazlo"));
        QVERIFY(ends(chat));
        QCOMPARE(asked.count(), 0);
        QVERIFY2(textAt(chat, 1).contains(why), qPrintable(textAt(chat, 1)));
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("(tool_response)Error: ")));
        // Ni lo que sí valía: todo sigue donde estaba, y lo de antes, intacto.
        QVERIFY(QFile::exists(dir.filePath("otro.txt")));
        QCOMPARE(read(dir.filePath("destino/a.txt")), QByteArray("el de antes"));
        QCOMPARE(read(dir.filePath("a.txt")), QByteArray("nuevo"));
    }

    // A otro disco se copia y, con la copia entera, se quita el original.
    void aOtroDiscoCopiaYQuita() {
        QTemporaryDir dir;
        const QString here = QStorageInfo(dir.path()).rootPath();
        std::unique_ptr<QTemporaryDir> other;
        for (const QStorageInfo& volume : QStorageInfo::mountedVolumes()) {
            if (!volume.isValid() || !volume.isReady() || volume.isReadOnly() || volume.rootPath() == here ||
                volume.bytesAvailable() < 64 * 1024 * 1024)
                continue;
            auto candidate = std::make_unique<QTemporaryDir>(QDir(volume.rootPath()).filePath("hexcore-prueba-XXXXXX"));
            // Como root se puede escribir en montajes del sistema (/usr/lib/... en
            // WSL), pero mover allí se rechaza: no sirven de otro disco.
            if (candidate->isValid() && hexcore::TrashTool::refusal(candidate->path()).isEmpty()) {
                other = std::move(candidate);
                break;
            }
        }
        if (!other)
            QSKIP("no hay otro disco donde escribir");
        QVERIFY(write(dir.filePath("lote/grande.bin"), QByteArray(20 * 1024 * 1024, 'g')));
        QVERIFY(write(dir.filePath("lote/sub/nota.txt"), "una nota"));
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "move"}, "move_items",
                      {{"paths", QJsonArray{dir.filePath("lote")}}, {"to", other->path()}}));
        QVERIFY(asks(chat));
        QVERIFY(chat.permission().value("text").toString().contains(QStringLiteral("It goes to another drive")));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("(tool_response)Moved (1), now at:")), qPrintable(textAt(chat, 1)));
        QVERIFY(!QFileInfo::exists(dir.filePath("lote")));
        QCOMPARE(QFileInfo(other->filePath("lote/grande.bin")).size(), 20 * 1024 * 1024);
        QCOMPARE(read(other->filePath("lote/sub/nota.txt")), QByteArray("una nota"));
    }

    // El mismo camino, forzado, para probarlo también con un disco solo:
    // copia con sus fechas y lo de dentro, y quita el original.
    void copiandoLlegaEnteroYSeQuitaElOriginal() {
        QTemporaryDir dir;
        QByteArray big(20 * 1024 * 1024, 'g');
        big[9 * 1024 * 1024] = 'X';
        QVERIFY(write(dir.filePath("lote/grande.bin"), big));
        QVERIFY(write(dir.filePath("lote/sub/nota.txt"), "una nota"));
        QVERIFY(QDir(dir.path()).mkpath("lote/vacia"));
        QVERIFY(write(dir.filePath("suelto.txt"), "suelto"));
        const QDateTime old = QDateTime::currentDateTime().addDays(-400);
        {
            QFile note(dir.filePath("lote/sub/nota.txt"));
            QVERIFY(note.open(QIODevice::ReadWrite) && note.setFileTime(old, QFileDevice::FileModificationTime));
        }
        ChatSession chat;
        qobject_cast<ItemMover*>(chat.agentTool(QStringLiteral("move")))->setAlwaysCopy(true);
        QVERIFY(agent(chat, {"disk_explore", "move"}, "move_items",
                      {{"paths", QJsonArray{dir.filePath("lote"), dir.filePath("suelto.txt")}}, {"to", dir.filePath("otro")}}));
        QVERIFY(asks(chat));
        QVERIFY(chat.permission().value("text").toString().contains(QStringLiteral("It goes to another drive")));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("(tool_response)Moved (2), now at:")), qPrintable(textAt(chat, 1)));
        QVERIFY(!QFileInfo::exists(dir.filePath("lote")) && !QFileInfo::exists(dir.filePath("suelto.txt")));
        QCOMPARE(read(dir.filePath("otro/lote/grande.bin")), big);
        QCOMPARE(read(dir.filePath("otro/lote/sub/nota.txt")), QByteArray("una nota"));
        QCOMPARE(read(dir.filePath("otro/suelto.txt")), QByteArray("suelto"));
        QVERIFY(QFileInfo(dir.filePath("otro/lote/vacia")).isDir());
        QVERIFY(qAbs(QFileInfo(dir.filePath("otro/lote/sub/nota.txt")).lastModified().secsTo(old)) < 5);
    }

    // Parado a media copia, lo copiado se deshace y el original sigue entero;
    // y lo que dijo la herramienta queda en el historial: Parar espera a saber
    // qué se hizo, no tira la vuelta.
    void paradoAMediaCopiaElOriginalSigue() {
        QTemporaryDir dir;
        for (int i = 0; i < 6; ++i)
            QVERIFY(write(dir.filePath(QStringLiteral("lote/trozo%1.bin").arg(i)), QByteArray(48 * 1024 * 1024, char('a' + i))));
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        qobject_cast<ItemMover*>(chat.agentTool(QStringLiteral("move")))->setAlwaysCopy(true);
        QVERIFY(agent(chat, {"disk_explore", "move"}, "move_items",
                      {{"paths", QJsonArray{dir.filePath("lote")}}, {"to", dir.filePath("otro")}}));
        QVERIFY(asks(chat));
        chat.answerPermission(true);
        // En cuanto empieza a haber algo en el destino, se para.
        QVERIFY(QTest::qWaitFor([&] { return QFileInfo::exists(dir.filePath("otro/lote")); }, 10000));
        chat.stop();
        QVERIFY(ends(chat));
        for (int i = 0; i < 6; ++i)
            QCOMPARE(QFileInfo(dir.filePath(QStringLiteral("lote/trozo%1.bin").arg(i))).size(), 48 * 1024 * 1024);
        // Lo deshecho ya no está cuando el turno acaba: se esperó a ello.
        QVERIFY(!QFileInfo::exists(dir.filePath("otro/lote")));
        const QList<hexcore::StoredMessage> saved = store.messages(chat.currentConversation());
        QCOMPARE(saved.size(), 2);
        QCOMPARE(saved[1].note, QStringLiteral("cancelled"));
        QVERIFY(saved[0].inContext && saved[1].inContext);
        QVERIFY2(saved[1].tools.contains(QStringLiteral("move_items")) &&
                     saved[1].tools.contains(QStringLiteral("it was stopped")),
                 qPrintable(saved[1].tools));
    }

    // Un destino que, por una unión o un enlace, va a parar a una carpeta del
    // sistema se rechaza igual que con su nombre de verdad; ni se pregunta.
    void elDestinoPorUnEnlaceAlSistemaNoVale() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("mio.txt"), "mio"));
        // El atajo lleva a la carpeta del sistema de verdad; el nombre de
        // dentro no existe allí (y sin el arreglo tampoco se podría crear sin
        // ser administrador).
#ifdef Q_OS_WIN
        const QString system = QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot"));
        const QString link = dir.filePath("atajo");
        QCOMPARE(QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(link),
                                           QDir::toNativeSeparators(system)}), 0);
#else
        const QString system = QStringLiteral("/usr");
        const QString link = dir.filePath("atajo");
        QVERIFY(QFile::link(system, link));
#endif
        const auto unlink = qScopeGuard([&] { QDir().rmdir(link) || QFile::remove(link); });
        const QString inside = QStringLiteral("/hexcore-prueba-no-debe-existir");
        QVERIFY(!QFileInfo::exists(system + inside));
        QVERIFY(hexcore::TrashTool::landsInSystem(link));
        QVERIFY(hexcore::TrashTool::landsInSystem(link + inside + "/aun/mas"));
        QVERIFY(!hexcore::TrashTool::landsInSystem(dir.filePath("otra/que/no/existe")));
        QVERIFY(!hexcore::TrashTool::insideSystem(link + inside));   // por el nombre solo no se ve
        {
            ChatSession chat;
            QVERIFY(agent(chat, {"disk_explore", "move"}, "move_items",
                          {{"paths", QJsonArray{dir.filePath("mio.txt")}}, {"to", link + inside}}));
            chat.send(QStringLiteral("hazlo"));
            QVERIFY(ends(chat));
            QVERIFY(chat.permission().isEmpty());
            QVERIFY2(textAt(chat, 1).contains(QStringLiteral("operating system's folders; nothing is moved")), qPrintable(textAt(chat, 1)));
            QVERIFY(QFileInfo::exists(dir.filePath("mio.txt")));
            QVERIFY(!QFileInfo::exists(system + inside));
        }
        {
            ChatSession chat;
            QVERIFY(agent(chat, {"disk_explore", "move"}, "create_folder", {{"path", link + inside}}));
            chat.send(QStringLiteral("hazlo"));
            QVERIFY(ends(chat));
            QVERIFY2(textAt(chat, 1).contains(QStringLiteral("nothing is created there")), qPrintable(textAt(chat, 1)));
            QVERIFY(!QFileInfo::exists(system + inside));
        }
    }

    // Parar después de que otra llamada de la vuelta ya cambiara algo: la
    // vuelta se guarda con lo hecho y con lo que no llegó a hacerse, para que
    // ni el modelo ni la memoria lo pierdan.
    void pararTrasUnCambioLoGuarda() {
        QTemporaryDir dir;
        const QString first = dir.filePath("primera");
        const QString second = dir.filePath("segunda");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"disk_explore", "move"});
        const QJsonArray both{QJsonObject{{"name", "create_folder"}, {"arguments", QJsonObject{{"path", first}}}},
                              QJsonObject{{"name", "create_folder"}, {"arguments", QJsonObject{{"path", second}}}}};
        QVERIFY(startReady(chat, withTools(QString::fromUtf8(QJsonDocument(QJsonArray{QJsonValue(both)}).toJson(QJsonDocument::Compact)))));
        QVERIFY(asks(chat));
        chat.answerPermission(true);
        // La segunda pregunta: la primera carpeta ya está hecha.
        QVERIFY(QTest::qWaitFor([&] { return chat.permission().value("serial").toInt() == 2; }, 10000));
        QVERIFY(QFileInfo(first).isDir());
        chat.stop();
        QVERIFY(ends(chat));
        QVERIFY(!QFileInfo::exists(second));
        const QList<hexcore::StoredMessage> saved = store.messages(chat.currentConversation());
        QCOMPARE(saved.size(), 2);
        QCOMPARE(saved[1].note, QStringLiteral("cancelled"));
        QVERIFY(saved[0].inContext && saved[1].inContext);
        const QJsonArray rounds = QJsonDocument::fromJson(saved[1].tools.toUtf8()).array();
        QCOMPARE(rounds.size(), 1);
        const QJsonArray calls = rounds.first().toArray();
        QCOMPARE(calls.size(), 2);
        QVERIFY2(calls[0]["result"].toString().startsWith(QStringLiteral("Created the folder")),
                 qPrintable(calls[0]["result"].toString()));
        QVERIFY(calls[0]["permission"]["allowed"].toBool());
        QCOMPARE(calls[1]["result"].toString(),
                 QStringLiteral("Not done: the person stopped the reply before this call ran."));
        QVERIFY(calls[1]["declined"].toBool());
    }

    // Parar mientras pregunta, sin nada hecho en la vuelta: se tira como
    // antes, y el mensaje no se le vuelve a mandar al modelo.
    void pararSinCambiosNoGuardaLaVuelta() {
        QTemporaryDir dir;
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(agent(chat, {"disk_explore", "move"}, "create_folder", {{"path", dir.filePath("nada")}}));
        QVERIFY(asks(chat));
        chat.stop();
        QVERIFY(ends(chat));
        const QList<hexcore::StoredMessage> saved = store.messages(chat.currentConversation());
        QCOMPARE(saved.size(), 2);
        QCOMPARE(saved[1].note, QStringLiteral("cancelled"));
        QVERIFY(!saved[0].inContext && !saved[1].inContext);
        QVERIFY(saved[1].tools.isEmpty());
    }

    // Cada vuelta se guarda al cerrarse. Mientras no hay ninguna, el turno
    // está fuera del contexto y la respuesta, «interrumpida»: si Hex muere
    // ahí, al reabrir no se le manda al modelo una respuesta vacía. Con una
    // vuelta cerrada, entra con ella: lo que ya cambió no se pierde.
    void cadaVueltaSeGuardaAlCerrarse() {
        QTemporaryDir dir;
        const QString first = dir.filePath("una");
        const QString second = dir.filePath("dos");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"disk_explore", "move"});
        const QJsonArray rounds{QJsonObject{{"name", "create_folder"}, {"arguments", QJsonObject{{"path", first}}}},
                                QJsonObject{{"name", "create_folder"}, {"arguments", QJsonObject{{"path", second}}}}};
        QVERIFY(startReady(chat, withTools(QString::fromUtf8(QJsonDocument(rounds).toJson(QJsonDocument::Compact)))));
        QVERIFY(asks(chat));
        QList<hexcore::StoredMessage> saved = store.messages(chat.currentConversation());
        QCOMPARE(saved.size(), 2);
        QVERIFY(!saved[0].inContext && !saved[1].inContext);
        QCOMPARE(saved[1].note, QStringLiteral("interrupted"));
        QVERIFY(saved[1].tools.isEmpty());
        chat.answerPermission(true);
        QVERIFY(QTest::qWaitFor([&] { return chat.permission().value("serial").toInt() == 2; }, 10000));
        saved = store.messages(chat.currentConversation());
        QVERIFY(saved[0].inContext && saved[1].inContext);
        QCOMPARE(saved[1].note, QStringLiteral("interrupted"));
        QCOMPARE(QJsonDocument::fromJson(saved[1].tools.toUtf8()).array().size(), 1);
        QVERIFY(saved[1].tools.contains(QStringLiteral("Created the folder")));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        saved = store.messages(chat.currentConversation());
        QCOMPARE(saved[1].note, QString());
        QVERIFY(saved[0].inContext && saved[1].inContext);
        QCOMPARE(QJsonDocument::fromJson(saved[1].tools.toUtf8()).array().size(), 2);
        QVERIFY(!saved[1].text.isEmpty());
    }

    void creaUnaCarpetaConPermiso() {
        QTemporaryDir dir;
        const QString path = dir.filePath("nueva/dentro");
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "move"}, "create_folder", {{"path", path}}));
        QVERIFY(asks(chat));
        QCOMPARE(chat.permission().value("title").toString(), QStringLiteral("Create this folder?"));
        QCOMPARE(chat.permission().value("total").toString(), QString());
        QVERIFY(!QFileInfo::exists(path));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QVERIFY(QFileInfo(path).isDir());
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("(tool_response)Created the folder %1.").arg(QDir::toNativeSeparators(path))),
                 qPrintable(textAt(chat, 1)));
    }

    // Vaciar la papelera: se pregunta con lo que ocupa cada una y avisando de
    // que no tiene vuelta atrás. (Con papeleras de mentira.)
    void vaciaLaPapeleraConPermiso() {
        ChatSession chat;
        auto* tool = chat.findChild<BinEmptier*>();
        QVERIFY(tool);
        QStringList emptied;
        tool->setBins([] { return QList<BinEmptier::Bin>{{"C:/", 3LL << 30}, {"D:/", 1LL << 30}}; });
        tool->setEmptier([&](const QString& root, QString* why) {
            if (root == "D:/") {
                *why = QStringLiteral("in use");
                return false;
            }
            emptied.append(root);
            return true;
        });
        QVERIFY(agent(chat, {"disk_explore", "trash"}, "empty_recycle_bin", {}));
        QVERIFY(asks(chat));
        QCOMPARE(chat.permission().value("title").toString(), QStringLiteral("Empty the recycle bin?"));
        QVERIFY(chat.permission().value("permanent").toBool());
        QCOMPARE(chat.permission().value("total").toString(), QStringLiteral("4.0 GB"));
        QCOMPARE(chat.permission().value("items").toList().size(), 2);
        QVERIFY(emptied.isEmpty());
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QCOMPARE(emptied, QStringList{"C:/"});
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("(tool_response)Emptied the recycle bin of %1: 3.0 GB freed.\n"
                                                "The recycle bin of %2 could not be emptied: in use.")
                                     .arg(QDir::toNativeSeparators("C:/"), QDir::toNativeSeparators("D:/"))),
                 qPrintable(prompt));
    }

    // Solo la de un disco; y vacía, no hay nada que preguntar.
    void vaciaSoloLaDeUnDiscoYNoPreguntaSiEstaVacia() {
        {
            ChatSession chat;
            auto* tool = chat.findChild<BinEmptier*>();
            QStringList emptied;
            tool->setBins([] { return QList<BinEmptier::Bin>{{"C:/", 3LL << 30}, {"D:/", 1LL << 30}}; });
            tool->setEmptier([&](const QString& root, QString*) { emptied.append(root); return true; });
            QVERIFY(agent(chat, {"disk_explore", "trash"}, "empty_recycle_bin", {{"drive", "d:"}}));
            QVERIFY(asks(chat));
            QCOMPARE(chat.permission().value("items").toList().size(), 1);
            chat.answerPermission(true);
            QVERIFY(ends(chat));
            QCOMPARE(emptied, QStringList{"D:/"});
        }
        ChatSession chat;
        auto* tool = chat.findChild<BinEmptier*>();
        tool->setBins([] { return QList<BinEmptier::Bin>{}; });
        tool->setEmptier([](const QString&, QString*) { return true; });
        QVERIFY(agent(chat, {"disk_explore", "trash"}, "empty_recycle_bin", {}));
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        chat.send(QStringLiteral("hazlo"));
        QVERIFY(ends(chat));
        QCOMPARE(asked.count(), 0);
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("The recycle bin is already empty")), qPrintable(textAt(chat, 1)));
    }

    // Salir con una de estas trabajando: se espera a que acabe antes de
    // destruir lo que usa, no después. El testigo va dentro de la función que
    // la herramienta guarda: se destruye con sus miembros.
    // Una letra hecha con `subst` no es un volumen: Windows no dice cuál es su
    // papelera. Aun así se le da el tope de siempre, para mirar si cabe, en
    // vez de darla por quitada o sin tope.
    void laPapeleraDeUnaLetraDeSubst() {
#ifndef Q_OS_WIN
        QSKIP("Solo en Windows");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString letter;
        for (char c = 'Z'; c >= 'G' && letter.isEmpty(); --c)
            if (!QDir(QStringLiteral("%1:/").arg(QLatin1Char(c))).exists())
                letter = QStringLiteral("%1:").arg(QLatin1Char(c));
        if (letter.isEmpty())
            QSKIP("No queda ninguna letra de unidad libre");
        if (QProcess::execute(QStringLiteral("subst"), {letter, QDir::toNativeSeparators(dir.path())}) != 0)
            QSKIP("subst no se pudo usar");
        const auto undo = qScopeGuard([&] { QProcess::execute(QStringLiteral("subst"), {letter, QStringLiteral("/d")}); });
        QVERIFY(QDir(letter + QLatin1Char('/')).exists());
        const hexcore::TrashTool::Bin real = hexcore::TrashTool::systemBin(dir.path());
        const hexcore::TrashTool::Bin bin = hexcore::TrashTool::systemBin(letter + QStringLiteral("/fichero.bin"));
        QVERIFY(!bin.off);
        QVERIFY2(bin.limit > 0, qPrintable(QString::number(bin.limit)));
        // Es el mismo disco que la carpeta de verdad: un tope del mismo orden.
        QVERIFY2(real.limit <= 0 || (bin.limit >= real.limit / 4 && bin.limit <= real.limit * 4),
                 qPrintable(QStringLiteral("%1 frente a %2").arg(bin.limit).arg(real.limit)));
#endif
    }

    void salirConLaHerramientaTrabajandoEsperaAntes() {
        struct Witness {
            std::shared_ptr<std::atomic_bool> gone;
            ~Witness() {
                if (gone)
                    gone->store(true);
            }
        };
        const auto gone = std::make_shared<std::atomic_bool>(false);
        const auto working = std::make_shared<std::atomic_bool>(false);
        const auto goneWhileWorking = std::make_shared<std::atomic_bool>(false);
        auto* tool = new BinEmptier;
        tool->setBins([] { return QList<BinEmptier::Bin>{{"C:/", 1LL << 30}}; });
        {
            // Uno solo, sin copias: su destructor es el aviso.
            const auto witness = std::make_shared<Witness>();
            witness->gone = gone;
            tool->setEmptier([witness, gone, working, goneWhileWorking](const QString&, QString*) {
                // Copias en la pila del hilo: valen aunque la función se destruya.
                const auto destroyed = gone;
                const auto seen = goneWhileWorking;
                working->store(true);
                QThread::msleep(300);
                seen->store(destroyed->load());
                return true;
            });
        }
        QSignalSpy asked(tool, &hexcore::ChatTool::permissionNeeded);
        tool->run({QStringLiteral("1"), QStringLiteral("empty_recycle_bin"), {}}, {});
        QTRY_COMPARE_WITH_TIMEOUT(asked.count(), 1, 5000);
        tool->permit(true);
        QTRY_VERIFY_WITH_TIMEOUT(working->load(), 5000);
        QVERIFY(!gone->load());
        delete tool;
        QVERIFY(gone->load());
        QVERIFY2(!goneWhileWorking->load(), "sus miembros se destruyeron con el trabajo aún en marcha");
    }
};

QTEST_MAIN(ChatSessionChangesTest)
#include "test_chat_session_changes.moc"
