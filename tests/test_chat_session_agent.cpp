// El modo agente: una conversación aparte de las del chat, con las herramientas
// del catálogo que se le elijan, y las de mirar el disco.
#include "chat_session_fixture.hpp"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <filesystem>
#include <QRegularExpression>
#include <QStandardPaths>

#include "hexcore/disk_tools.hpp"
#include "hexcore/own_folders.hpp"
#include "hexcore/trash_tool.hpp"

using hexcore::DiskExplorer;
using hexcore::ToolCall;
using hexcore::ToolResult;
using hexcore::TrashTool;

namespace {

// Una carpeta con un fichero grande, y dentro otra con dos pequeños.
void fill(const QTemporaryDir& dir) {
    QVERIFY(!file(dir, QStringLiteral("grande.bin"), QByteArray(3 * 1024 * 1024, 'x')).isEmpty());
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sub/dentro")));
    QVERIFY(!file(dir, QStringLiteral("sub/nota.txt"), QByteArray(10, 'a')).isEmpty());
    QVERIFY(!file(dir, QStringLiteral("sub/dentro/viejo.log"), QByteArray(2038, 'b')).isEmpty());
}

QString callsJson(const QList<QPair<QString, QJsonObject>>& calls) {
    QJsonArray script;
    for (const auto& [name, arguments] : calls)
        script.append(QJsonObject{{"name", name}, {"arguments", arguments}});
    return QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact));
}

// Ejecuta una llamada de la herramienta y espera lo que devuelve.
ToolResult runTool(DiskExplorer& tool, const QString& name, const QJsonObject& arguments) {
    ToolResult got;
    bool done = false;
    const auto link = QObject::connect(&tool, &DiskExplorer::finished, &tool, [&](const ToolResult& result) {
        got = result;
        done = true;
    });
    ToolCall call;
    call.id = QStringLiteral("c1");
    call.name = name;
    call.arguments = arguments;
    tool.run(call, {});
    [&] { QTRY_VERIFY_WITH_TIMEOUT(done, 120000); }();
    QObject::disconnect(link);
    return got;
}

// Una sesión en modo agente con la papelera puesta y una papelera de
// mentira que apunta lo que le llega (y lo quita de en medio).
struct Trash {
    ChatSession chat;
    QStringList moved;
    // La papelera de mentira: sin tope, salvo que la prueba ponga uno.
    TrashTool::Bin bin;
    void start(const QStringList& paths) {
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"disk_explore", "trash"});
        auto* tool = qobject_cast<TrashTool*>(chat.agentTool(QStringLiteral("trash")));
        QVERIFY(tool);
        tool->setBin([this](const QString&) { return bin; });
        tool->setMover([this](const QString& path, QString* why) {
            if (path.endsWith(QStringLiteral("atascado.txt"))) {
                *why = QStringLiteral("in use");
                return false;
            }
            moved.append(path);
            return QFileInfo(path).isDir() ? QDir(path).removeRecursively() : QFile::remove(path);
        });
        QJsonArray list;
        for (const QString& path : paths)
            list.append(path);
        QVERIFY(startReady(chat, withTools(callsJson({{"move_to_trash", {{"paths", list}}}}))));
    }
};

}

class ChatSessionAgentTest : public QObject {
    Q_OBJECT
private slots:
    // En modo agente el modelo tiene las herramientas del catálogo que se
    // eligieron y ninguna del chat; la conversación se guarda como de agente y
    // no sale entre las del chat.
    void elAgenteMiraElDiscoEnSuPropiaConversacion() {
        QTemporaryDir dir;
        fill(dir);
        const QString native = QDir::toNativeSeparators(dir.path());
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        CannedWeb web;
        ChatSession chat;
        chat.setStore(&store);
        chat.setWeb(&web);
        QCOMPARE(chat.mode(), QStringLiteral("chat"));
        QSignalSpy modeChanged(&chat, &ChatSession::modeChanged);
        chat.setMode(QStringLiteral("agent"));
        QCOMPARE(modeChanged.count(), 1);
        // El catálogo trae la de mirar el disco, que solo lee y va puesta de entrada.
        // Las que cambian cosas están en el catálogo, pero no puestas.
        // Trece entradas con catorce herramientas: vaciar la papelera va con mandar a ella.
        QCOMPARE(chat.agentCatalog().size(), 13);
        QCOMPARE(chat.agentCatalog().at(1).toMap().value("id").toString(), QStringLiteral("trash"));
        QVERIFY(chat.agentCatalog().at(1).toMap().value("changes").toBool());
        QCOMPARE(chat.agentCatalog().first().toMap().value("id").toString(), QStringLiteral("disk_explore"));
        QVERIFY(!chat.agentCatalog().first().toMap().value("changes").toBool());
        QCOMPARE(chat.agentCatalog().at(2).toMap().value("id").toString(), QStringLiteral("delete"));
        QCOMPARE(chat.agentCatalog().at(3).toMap().value("id").toString(), QStringLiteral("move"));
        QVERIFY(chat.agentCatalog().at(3).toMap().value("changes").toBool());
        QCOMPARE(chat.agentCatalog().at(4).toMap().value("id").toString(), QStringLiteral("open_programs"));
        QCOMPARE(chat.agentCatalog().at(4).toMap().value("within").toString(), QString());
        QCOMPARE(chat.agentCatalog().at(5).toMap().value("id").toString(), QStringLiteral("close_programs"));
        QCOMPARE(chat.agentCatalog().at(5).toMap().value("within").toString(), QStringLiteral("open_programs"));
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "open_programs", "find_programs", "system_status", "files"}));
        // Lo que alguien tenía elegido con la entrada de antes sigue valiendo.
        chat.setAgentTools({"disk_explore", "empty_bin"});
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "trash"}));
        chat.setAgentTools({"disk_explore", "files"});
        // Cuelgan de la del disco: sin ella no se cargan, y al quitarla se van.
        QCOMPARE(chat.agentCatalog().first().toMap().value("within").toString(), QString());
        QCOMPARE(chat.agentCatalog().at(3).toMap().value("within").toString(), QStringLiteral("disk_explore"));
        chat.setAgentTools({"trash", "delete"});
        QVERIFY(chat.agentTools().isEmpty());
        chat.setAgentTools({"delete", "disk_explore"});
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "delete"}));
        chat.setAgentTools({"disk_explore"});

        QVERIFY(startReady(chat, withTools(callsJson({
            {"folder_sizes", {{"path", dir.path()}}},
            {"find_files", {{"path", native}, {"name", "*.log"}}}}))));
        // Aunque se pida la web, en modo agente no entra.
        chat.send(QStringLiteral("que ocupa sitio"), {}, {}, true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.startsWith(QStringLiteral(
                     "pre: <bos>(tools)update_plan;pack_files;unpack_zip;desk_read;desk_edit;desk_write;desk_add;save_note;disk_overview;folder_sizes;find_files;find_duplicates;cleanup_candidates;</tools><system>You are an assistant")),
                 qPrintable(prompt.left(200)));
        QVERIFY(prompt.contains(QStringLiteral("They only read: they never change or delete anything.")));
        QVERIFY(!prompt.contains(QStringLiteral("create_document")));
        // La carpeta, medida: lo grande arriba, y la subcarpeta con todo lo suyo.
        QVERIFY2(prompt.contains(QStringLiteral("Folder %1: 3.0 MB in 3 files.\n").arg(native)), qPrintable(prompt));
        QVERIFY(prompt.contains(QStringLiteral("\n3.0 MB | 1 | grande.bin\n2.0 KB | 2 | sub/")));
        // Y las carpetas de más abajo donde están los ficheros, sin bajar una a una.
        QVERIFY2(prompt.contains(QStringLiteral("Folders at any depth whose own files take the most")), qPrintable(prompt));
        QVERIFY(prompt.contains(QStringLiteral("\n2.0 KB | %1\n10 B | %2")
                                    .arg(QDir::toNativeSeparators(dir.filePath("sub/dentro")),
                                         QDir::toNativeSeparators(dir.filePath("sub")))));
        // Y la búsqueda, con su ruta entera.
        QVERIFY2(prompt.contains(QStringLiteral("1 files (2.0 KB) under %1 with name \"*.log\".\n").arg(native)),
                 qPrintable(prompt));
        QVERIFY(prompt.contains(QDir::toNativeSeparators(dir.filePath(QStringLiteral("sub/dentro/viejo.log")))));
        QVERIFY(textAt(chat, 1, MessageModel::NoteRole).isEmpty());
        QCOMPARE(web.asked.size(), 0);

        // Guardada como de agente, con sus herramientas, y solo en su lista.
        const qint64 id = chat.currentConversation();
        QVERIFY(id != 0);
        QCOMPARE(store.conversation(id).mode, QStringLiteral("agent"));
        QCOMPARE(store.conversation(id).tools, QStringList{"disk_explore"});
        QCOMPARE(chat.conversations()->rowCount(), 1);
        chat.setMode(QStringLiteral("chat"));
        QCOMPARE(chat.conversations()->rowCount(), 0);
        QCOMPARE(chat.currentConversation(), 0);
        QCOMPARE(chat.messages()->rowCount(), 0);
        // En el chat todo sigue como siempre: sus herramientas, no las del agente.
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(textAt(chat, 1).startsWith(QStringLiteral("pre: <bos>(tools)update_plan;create_document;create_zip;to_desk;desk_read;desk_edit;desk_write;desk_create;</tools>")),
                 qPrintable(textAt(chat, 1).left(120)));
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("que ocupa sitio")));
        QCOMPARE(chat.conversations()->rowCount(), 1);
        // Abrir la de agente vuelve a su modo, con lo suyo.
        chat.openConversation(id);
        QCOMPARE(chat.mode(), QStringLiteral("agent"));
        QCOMPARE(chat.messages()->rowCount(), 2);
        QCOMPARE(chat.conversations()->rowCount(), 1);
    }

    // Lo elegido vale para todas las conversaciones: sin la herramienta, no
    // se le declara; ponerla vale desde el mensaje siguiente, y abrir otra
    // conversación no lo cambia.
    void lasHerramientasElegidasValenParaTodas() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setMode(QStringLiteral("agent"));
        QSignalSpy toolsChanged(&chat, &ChatSession::agentToolsChanged);
        chat.setAgentTools({"no_existe"});
        QVERIFY(chat.agentTools().isEmpty());
        QCOMPARE(toolsChanged.count(), 1);
        QVERIFY(startReady(chat, withTools(callsJson({{"disk_overview", {}}}))));
        chat.send(QStringLiteral("mira el disco"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QVERIFY2(!textAt(chat, 1).contains(QStringLiteral("(tools)")), qPrintable(textAt(chat, 1).left(120)));
        const qint64 without = chat.currentConversation();
        // Se le pone a media conversación: vale desde el mensaje siguiente.
        chat.setAgentTools({"disk_explore"});
        chat.send(QStringLiteral("ahora si"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY2(textAt(chat, 3).contains(QStringLiteral("(tool_response)Drives:\n")), qPrintable(textAt(chat, 3)));
        QVERIFY(textAt(chat, 3).contains(QStringLiteral("\nHome: ")));
        // De cada disco, lo ocupado: es con lo que comparar lo que encuentre.
        QVERIFY(QRegularExpression(QStringLiteral("B total, [0-9.]+ [KMGT]?B used, [0-9.]+ [KMGT]?B free \\(\\d+% free\\)"))
                    .match(textAt(chat, 3)).hasMatch());
        // Otra conversación, y volver a la primera: sigue lo que está encendido.
        chat.newConversation();
        chat.setAgentTools({"disk_explore", "trash"});
        chat.send(QStringLiteral("otra"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(chat.currentConversation() != without);
        chat.openConversation(without);
        QCOMPARE(chat.agentTools(), (QStringList{"disk_explore", "trash"}));
    }

    // El agente no lee la memoria entre conversaciones ni le deja nada.
    void elAgenteNoUsaLaMemoria() {
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        FakeMemory memory;
        memory.block = QStringLiteral("La persona se llama Ana.");
        ChatSession chat;
        chat.setStore(&store);
        chat.setMemoryHooks(&memory);
        chat.setMode(QStringLiteral("agent"));
        QVERIFY(startReady(chat, {"--bos", "<bos>"}));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(memory.asked, 0);
        QVERIFY(memory.saved.isEmpty());
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("Ana")));
        // En el chat, sí.
        chat.setMode(QStringLiteral("chat"));
        chat.send(QStringLiteral("hola"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 5000);
        QCOMPARE(memory.asked, 1);
        QCOMPARE(memory.saved.size(), 1);
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("Ana")));
    }

    // Encadenar llamadas es el trabajo del agente: el tope del chat no le vale.
    void elAgentePuedeLlamarMasVeces() {
        QList<QPair<QString, QJsonObject>> calls;
        for (int i = 0; i < 10; ++i)
            calls.append(qMakePair(QStringLiteral("disk_overview"), QJsonObject{{"vez", i}}));   // la misma tal cual no se repite
        ChatSession chat;
        chat.setMode(QStringLiteral("agent"));
        QVERIFY(startReady(chat, withTools(callsJson(calls))));
        chat.send(QStringLiteral("mira mucho"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 15000);
        QCOMPARE(textAt(chat, 1).count(QStringLiteral("(tool_response)Drives:")), 10);
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("the limit of")));
    }

    // ---- Mandar a la papelera, con permiso ----

    // Nada se mueve hasta que la persona lo ve y acepta.
    void laPapeleraEsperaElPermiso() {
        QTemporaryDir dir;
        fill(dir);
        QVERIFY(!file(dir, QStringLiteral("atascado.txt"), "x").isEmpty());
        Trash trash;
        trash.start({dir.filePath("grande.bin"), dir.filePath("sub"), dir.filePath("atascado.txt")});
        ChatSession& chat = trash.chat;
        QVERIFY(chat.permission().isEmpty());
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        chat.send(QStringLiteral("borra eso"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.permission().isEmpty(), 10000);
        // Sigue el turno en marcha, esperando, sin haber tocado nada.
        QCOMPARE(chat.state(), ChatSession::State::Generating);
        QVERIFY(trash.moved.isEmpty());
        QVERIFY(QFileInfo::exists(dir.filePath("grande.bin")));
        // Lo que se le enseña: cada cosa con lo que ocupa, y el total.
        QCOMPARE(chat.permission().value("tool").toString(), QStringLiteral("trash"));
        const QVariantList items = chat.permission().value("items").toList();
        QCOMPARE(items.size(), 3);
        QCOMPARE(items[0].toMap().value("path").toString(), QDir::toNativeSeparators(dir.filePath("grande.bin")));
        QCOMPARE(items[0].toMap().value("size").toString(), QStringLiteral("3.0 MB"));
        QVERIFY(!items[0].toMap().value("folder").toBool());
        QVERIFY(items[1].toMap().value("folder").toBool());
        QCOMPARE(items[1].toMap().value("files").toInt(), 2);
        QCOMPARE(items[1].toMap().value("size").toString(), QStringLiteral("2.0 KB"));
        QCOMPARE(chat.permission().value("total").toString(), QStringLiteral("3.0 MB"));
        QVERIFY(!textAt(chat, 1, MessageModel::ActivityRole).isEmpty());

        chat.answerPermission(true);
        QVERIFY(chat.permission().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(trash.moved.size(), 2);
        QVERIFY(!QFileInfo::exists(dir.filePath("grande.bin")));
        QVERIFY(!QFileInfo::exists(dir.filePath("sub")));
        // Al modelo, lo que pasó de verdad: lo movido y lo que no se pudo.
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("(tool_response)Moved to the recycle bin (2). Their space on the disk is not free yet")), qPrintable(prompt));
        QVERIFY(prompt.contains(QStringLiteral("Could not be moved (1), they are still where they were:\n%1: in use")
                                    .arg(QDir::toNativeSeparators(dir.filePath("atascado.txt")))));
        QVERIFY(prompt.contains(QStringLiteral("Call it only when the person asked you to delete")));
    }

    // Si dice que no, no se mueve nada y el modelo se entera.
    void sinPermisoNoSeMueveNada() {
        QTemporaryDir dir;
        fill(dir);
        Trash trash;
        trash.start({dir.filePath("grande.bin")});
        ChatSession& chat = trash.chat;
        chat.send(QStringLiteral("borra eso"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.permission().isEmpty(), 10000);
        chat.answerPermission(false);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(trash.moved.isEmpty());
        QVERIFY(QFileInfo::exists(dir.filePath("grande.bin")));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("Nothing was moved or deleted: the person did not allow it")),
                 qPrintable(textAt(chat, 1)));
        // Contestar otra vez, sin nada esperando, no hace nada.
        chat.answerPermission(true);
        QVERIFY(trash.moved.isEmpty());
    }

    // Parar la respuesta mientras espera es no permitirlo.
    void pararMientrasEsperaEsQueNo() {
        QTemporaryDir dir;
        fill(dir);
        Trash trash;
        trash.start({dir.filePath("grande.bin")});
        ChatSession& chat = trash.chat;
        chat.send(QStringLiteral("borra eso"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.permission().isEmpty(), 10000);
        chat.stop();
        QVERIFY(chat.permission().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        chat.answerPermission(true);
        QTest::qWait(200);
        QVERIFY(trash.moved.isEmpty());
        QVERIFY(QFileInfo::exists(dir.filePath("grande.bin")));
    }

    // Lo que no cabe en la papelera no se manda ni se pregunta: Windows
    // borraría del todo lo más antiguo que hubiera en ella para hacerle sitio.
    void loQueNoCabeEnLaPapeleraNoSeManda() {
        QTemporaryDir dir;
        fill(dir);
        Trash trash;
        // Tope de 10 MB y 8 ya dentro: quedan 2, y esto son 3.
        trash.bin.limit = 10 * 1024 * 1024;
        trash.bin.used = 8 * 1024 * 1024;
        trash.start({dir.filePath("grande.bin"), dir.filePath("sub")});
        ChatSession& chat = trash.chat;
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        chat.send(QStringLiteral("borra eso"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(asked.count(), 0);
        QVERIFY(trash.moved.isEmpty());
        QVERIFY(QFileInfo::exists(dir.filePath("grande.bin")));
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("Error: nothing was moved, because it cannot go to the recycle bin in a way that could be restored")),
                 qPrintable(prompt));
        QVERIFY2(prompt.contains(QStringLiteral("has room for 2.0 MB now (it holds 8.0 MB of its 10.0 MB), and this takes 3.0 MB:")),
                 qPrintable(prompt));
        QVERIFY(prompt.contains(QStringLiteral("%1 (3.0 MB)").arg(QDir::toNativeSeparators(dir.filePath("grande.bin")))));
    }

    // Borrar del todo: otra herramienta, con el mismo permiso, que avisa de que
    // no hay vuelta atrás. Borra de verdad, y de un enlace a otra carpeta
    // quita el enlace y no lo que hay detrás.
    void borrarDelTodoTambienPidePermiso() {
        QTemporaryDir dir, other;
        fill(dir);
        QVERIFY(!file(other, QStringLiteral("no-tocar.txt"), "x").isEmpty());
        const QString link = dir.filePath("sub/enlace");
#ifdef Q_OS_WIN
        QCOMPARE(QProcess::execute(QStringLiteral("cmd"), {"/c", "mklink", "/J", QDir::toNativeSeparators(link),
                                                           QDir::toNativeSeparators(other.path())}), 0);
#else
        QVERIFY(QFile::link(other.path(), link));
#endif
        QVERIFY(QFileInfo::exists(link + "/no-tocar.txt"));
        ChatSession chat;
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"disk_explore", "delete"});
        QJsonArray list{dir.filePath("grande.bin"), dir.filePath("sub")};
        QVERIFY(startReady(chat, withTools(callsJson({{"delete_permanently", {{"paths", list}}}}))));
        chat.send(QStringLiteral("borra eso del todo"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.permission().isEmpty(), 10000);
        QCOMPARE(chat.permission().value("tool").toString(), QStringLiteral("delete"));
        QVERIFY(chat.permission().value("permanent").toBool());
        QVERIFY(QFileInfo::exists(dir.filePath("grande.bin")));
        chat.answerPermission(true);
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(!QFileInfo::exists(dir.filePath("grande.bin")));
        QVERIFY(!QFileInfo::exists(dir.filePath("sub")));
        QVERIFY(QFileInfo::exists(other.filePath("no-tocar.txt")));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("(tool_response)Deleted for good (2), their space is free now:\n")),
                 qPrintable(textAt(chat, 1)));
        // Lo que no se debe tocar, tampoco aquí.
        ChatSession second;
        second.setMode(QStringLiteral("agent"));
        second.setAgentTools({"disk_explore", "delete"});
        QVERIFY(startReady(second, withTools(callsJson({{"delete_permanently", {{"paths", QJsonArray{QDir::homePath()}}}}}))));
        QSignalSpy asked(&second, &ChatSession::permissionChanged);
        second.send(QStringLiteral("borra eso del todo"));
        QTRY_COMPARE_WITH_TIMEOUT(second.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(asked.count(), 0);
        QVERIFY(QFileInfo::exists(QDir::homePath()));
    }

    // Con la papelera quitada en ese disco sería un borrado del todo: tampoco.
    void conLaPapeleraQuitadaNoSeManda() {
        QTemporaryDir dir;
        fill(dir);
        Trash trash;
        trash.bin.off = true;
        trash.start({dir.filePath("sub")});
        ChatSession& chat = trash.chat;
        chat.send(QStringLiteral("borra eso"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QVERIFY(trash.moved.isEmpty());
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("There is no recycle bin on")), qPrintable(textAt(chat, 1)));
        // El disco de las pruebas es interno; los demás (USB, red) se dan por
        // sin papelera.
        QCOMPARE(hexcore::driveKind(dir.path()), QStringLiteral("fixed"));
        // La del sistema, la de verdad, se deja leer sin romperse.
        const TrashTool::Bin real = TrashTool::systemBin(dir.path());
        QVERIFY(real.used >= 0);
        qInfo("papelera de este disco: %lld MB de %lld MB", real.used >> 20, real.limit >> 20);
#ifdef Q_OS_WIN
        QVERIFY(real.limit > 0);
#endif
    }

    // Lo que no se debe tocar se rechaza sin preguntar siquiera, y entonces
    // no se mueve tampoco lo demás de esa llamada.
    void loQueNoSeDebeTocarNiSePregunta() {
        QTemporaryDir dir;
        fill(dir);
        QVERIFY(TrashTool::refusal(dir.filePath("grande.bin")).isEmpty());
        QVERIFY(TrashTool::refusal(dir.filePath("sub")).isEmpty());
        QVERIFY(TrashTool::refusal(QStringLiteral("cosas/mias")).contains(QStringLiteral("full path")));
        QVERIFY(TrashTool::refusal(dir.filePath("no-esta")).contains(QStringLiteral("does not exist")));
        QVERIFY(TrashTool::refusal(QDir::rootPath()).contains(QStringLiteral("whole drive")));
        QVERIFY(!TrashTool::refusal(QDir::homePath()).isEmpty());
        // Una carpeta protegida con otro nombre (una unión, un enlace) sigue
        // protegida; lo de dentro, como siempre, sí se puede.
        const QByteArray before = qgetenv("ProgramData");
        QDir().mkpath(dir.filePath("de-todos/dentro"));
        qputenv("ProgramData", QDir::toNativeSeparators(dir.filePath("de-todos")).toLocal8Bit());
        const QString link = dir.filePath("atajo");
#ifdef Q_OS_WIN
        QCOMPARE(QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(link),
                                           QDir::toNativeSeparators(dir.filePath("de-todos"))}), 0);
#else
        QVERIFY(QFile::link(dir.filePath("de-todos"), link));
#endif
        const QString viaLink = TrashTool::refusal(link);
        const QString inside = TrashTool::refusal(link + "/dentro");
        const QString direct = TrashTool::refusal(dir.filePath("de-todos"));
        QDir().rmdir(link) || QFile::remove(link);   // solo el atajo
        before.isNull() ? qunsetenv("ProgramData") : qputenv("ProgramData", before);
        QVERIFY(direct.contains(QStringLiteral("as a whole")));
        QVERIFY2(viaLink.contains(QStringLiteral("it leads to")) && viaLink.contains(QStringLiteral("as a whole")), qPrintable(viaLink));
        QVERIFY2(inside.isEmpty(), qPrintable(inside));
        // La de encima de la carpeta personal: en Windows, C:\Users; fuera,
        // /home o /, que ya se rechazan por ser enteras o el disco.
        const QString aboveHome = QFileInfo(QDir::homePath()).absolutePath();
#ifdef Q_OS_WIN
        QVERIFY(TrashTool::refusal(aboveHome).contains(QStringLiteral("person's own folder")));
#else
        QVERIFY(!TrashTool::refusal(aboveHome).isEmpty());
#endif
        QVERIFY(!TrashTool::refusal(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).isEmpty());
        QVERIFY(!TrashTool::refusal(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).isEmpty());
#ifdef Q_OS_WIN
        QVERIFY(TrashTool::refusal(QStringLiteral("C:\\Windows\\System32")).contains(QStringLiteral("operating system")));
        QVERIFY(TrashTool::refusal(QStringLiteral("c:/windows")).contains(QStringLiteral("operating system")));
        QVERIFY(!TrashTool::refusal(qEnvironmentVariable("ProgramFiles")).isEmpty());
#else
        QVERIFY(TrashTool::refusal(QStringLiteral("/usr/bin")).contains(QStringLiteral("operating system")));
#endif
        Trash trash;
        trash.start({dir.filePath("grande.bin"), QDir::homePath()});
        ChatSession& chat = trash.chat;
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        chat.send(QStringLiteral("borra eso"));
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 10000);
        QCOMPARE(asked.count(), 0);
        QVERIFY(trash.moved.isEmpty());
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("Error: nothing was moved, because these cannot be sent")),
                 qPrintable(textAt(chat, 1)));
    }

    // Lo de Hex (sus datos, los modelos, el motor, el programa) no se manda a la
    // papelera, ni se borra ni se mueve, y al medir sale marcado.
    void loDeHexNoSeToca() {
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath("datos/models"));
        QFile model(dir.filePath("datos/models/grande.hnf"));
        QVERIFY(model.open(QIODevice::WriteOnly));
        model.write(QByteArray(4096, 'x'));
        model.close();
        QDir().mkpath(dir.filePath("otra"));
        hexcore::setOwnFolders({QDir::toNativeSeparators(dir.filePath("datos"))});
        const QString inside = TrashTool::refusal(dir.filePath("datos/models/grande.hnf"));
        const QString whole = TrashTool::refusal(dir.path());
        const QString program = TrashTool::refusal(QCoreApplication::applicationFilePath());
        const QString other = TrashTool::refusal(dir.filePath("otra"));
        DiskExplorer tool;
        const ToolResult sizes = runTool(tool, "folder_sizes", {{"path", dir.path()}});
        const ToolResult overview = runTool(tool, "disk_overview", {});
        hexcore::setOwnFolders({});
        QVERIFY2(inside.contains(QStringLiteral("belongs to Hex")), qPrintable(inside));
        QVERIFY2(whole.contains(QStringLiteral("belongs to Hex")), qPrintable(whole));
        QVERIFY2(program.contains(QStringLiteral("belongs to Hex")), qPrintable(program));
        QVERIFY2(other.isEmpty(), qPrintable(other));
        QVERIFY2(sizes.text.contains(QStringLiteral("datos/ [Hex's own: never suggest removing it]")), qPrintable(sizes.text));
        QVERIFY2(!sizes.text.contains(QStringLiteral("otra/ [")), qPrintable(sizes.text));
        QVERIFY2(overview.text.contains(QStringLiteral("Hex's own folders")), qPrintable(overview.text));
        QVERIFY(overview.text.contains(QDir::toNativeSeparators(dir.filePath("datos"))));
    }

    // ---- Las herramientas del disco, solas ----

    void unaRutaQueNoValeSeDiceComoArreglarla() {
        QTemporaryDir dir;
        DiskExplorer tool;
        ToolResult result = runTool(tool, "folder_sizes", {});
        QVERIFY(result.failed);
        QCOMPARE(result.callId, QStringLiteral("c1"));
        QCOMPARE(result.name, QStringLiteral("folder_sizes"));
        QVERIFY(result.text.contains(QStringLiteral("path is missing")));
        result = runTool(tool, "folder_sizes", {{"path", "cosas/mias"}});
        QVERIFY(result.failed);
        QVERIFY(result.text.contains(QStringLiteral("is not a full path")));
        result = runTool(tool, "find_files", {{"path", dir.filePath("no-esta")}});
        QVERIFY(result.failed);
        QVERIFY2(result.text.contains(QStringLiteral("there is no folder")), qPrintable(result.text));
        QVERIFY(result.text.contains(QStringLiteral("disk_overview")));
        // Una carpeta vacía no es un fallo.
        result = runTool(tool, "folder_sizes", {{"path", dir.path()}});
        QVERIFY(!result.failed);
        QVERIFY(result.text.endsWith(QStringLiteral("It is empty.")));
    }

    void buscaPorNombreTamanoYAntiguedad() {
        QTemporaryDir dir;
        fill(dir);
        DiskExplorer tool;
        // Sin filtros: los mayores primero.
        ToolResult result = runTool(tool, "find_files", {{"path", dir.path()}});
        QVERIFY2(result.text.startsWith(QStringLiteral("3 files (3.0 MB) under ")), qPrintable(result.text));
        QVERIFY(result.text.indexOf(QStringLiteral("grande.bin")) < result.text.indexOf(QStringLiteral("viejo.log")));
        // Por trozo del nombre, sin distinguir mayúsculas.
        result = runTool(tool, "find_files", {{"path", dir.path()}, {"name", "NOTA"}});
        QVERIFY2(result.text.startsWith(QStringLiteral("1 files (10 B) under ")), qPrintable(result.text));
        // Por tamaño (también si el modelo manda el número como texto).
        result = runTool(tool, "find_files", {{"path", dir.path()}, {"min_size_mb", "1"}});
        QVERIFY2(result.text.startsWith(QStringLiteral("1 files (3.0 MB) under ")), qPrintable(result.text));
        QVERIFY(result.text.contains(QStringLiteral("at least 1.0 MB")));
        // Por antigüedad: todo es de ahora.
        result = runTool(tool, "find_files", {{"path", dir.path()}, {"older_than_days", 30}});
        QVERIFY2(result.text.startsWith(QStringLiteral("0 files (0 B) under ")), qPrintable(result.text));
        QVERIFY(!result.text.contains(QStringLiteral("Size |")));
    }

    // A mano: cuánto tarda en medir una carpeta de verdad (HEXCORE_DISK_BENCH).
    // Los ficheros repetidos: mismo contenido, se llamen como se llamen. Los
    // que solo miden igual no lo son, ni dos nombres del mismo fichero.
    void encuentraLosFicherosRepetidos() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("a/b")));
        QByteArray video(2 * 1024 * 1024, 'v');
        video[1024 * 1024] = 'X';
        QByteArray other = video;
        other[1500 * 1024] = 'Y';   // mismo tamaño y mismas puntas y medio, otro contenido
        QVERIFY(!file(dir, QStringLiteral("video.mp4"), video).isEmpty());
        QVERIFY(!file(dir, QStringLiteral("a/copia de video.mp4"), video).isEmpty());
        QVERIFY(!file(dir, QStringLiteral("a/b/otra.bin"), video).isEmpty());
        QVERIFY(!file(dir, QStringLiteral("a/parecido.mp4"), other).isEmpty());
        QVERIFY(!file(dir, QStringLiteral("nota.txt"), QByteArray(4000, 'n')).isEmpty());
        QVERIFY(!file(dir, QStringLiteral("a/nota igual.txt"), QByteArray(4000, 'n')).isEmpty());
        QVERIFY(QFile::link(dir.filePath("video.mp4"), dir.filePath("atajo.lnk")) || true);
        std::error_code error;
        std::filesystem::create_hard_link(std::filesystem::path(dir.filePath("video.mp4").toStdU16String()),
                                          std::filesystem::path(dir.filePath("mismo fichero.mp4").toStdU16String()), error);
        QVERIFY2(!error, error.message().c_str());
        DiskExplorer tool;
        const QString big = runTool(tool, "find_duplicates", {{"path", dir.path()}}).text;
        QVERIFY2(big.startsWith(QStringLiteral("1 groups of identical files of at least 1.0 MB under %1. The extra "
                                               "copies take 4.0 MB").arg(QDir::toNativeSeparators(dir.path()))),
                 qPrintable(big));
        QVERIFY2(big.contains(QStringLiteral("Group 1: 3 copies of 2.0 MB each, 4.0 MB extra\n")), qPrintable(big));
        QVERIFY(big.contains(QDir::toNativeSeparators(dir.filePath("a/b/otra.bin")) + QStringLiteral(" | last changed 20")));
        QVERIFY(!big.contains(QStringLiteral("parecido.mp4")));
        // De los dos nombres del mismo fichero sale uno solo.
        QCOMPARE(big.count(QStringLiteral("video.mp4 |")) + big.count(QStringLiteral("mismo fichero.mp4 |")), 2);
        QVERIFY(!big.contains(QStringLiteral("nota")));
        // Bajando el tamaño salen también los pequeños.
        const QString all = runTool(tool, "find_duplicates", {{"path", dir.path()}, {"min_size_mb", 0.001}}).text;
        QVERIFY2(all.startsWith(QStringLiteral("2 groups of identical files")), qPrintable(all));
        QVERIFY(all.contains(QStringLiteral("Group 2: 2 copies of 3.9 KB each, 3.9 KB extra")));
        const QString none = runTool(tool, "find_duplicates", {{"path", dir.filePath("a/b")}}).text;
        QCOMPARE(none, QStringLiteral("No identical files of at least 1.0 MB under %1.")
                           .arg(QDir::toNativeSeparators(dir.filePath("a/b"))));
        QVERIFY(runTool(tool, "find_duplicates", {}).failed);
    }

    // Lo que ocupan los sitios de siempre, con quién puede quitar cada cosa.
    void mideLoQueSePodriaLimpiar() {
        // Algo en los temporales, para que salgan seguro.
        QTemporaryDir dir;
        QVERIFY(!file(dir, QStringLiteral("resto.tmp"), QByteArray(11 * 1024 * 1024, 't')).isEmpty());
        DiskExplorer tool;
        // Con tope corto, que cada equipo tiene lo suyo: lo que no dé tiempo
        // a medir entero sale como «at least».
        if (!qEnvironmentVariableIsSet("HEXCORE_DISK_BENCH"))
            tool.setBudgetMs(3000);
        const ToolResult got = runTool(tool, "cleanup_candidates", {});
        QVERIFY(!got.failed);
        QVERIFY2(got.text.startsWith(QStringLiteral("The usual places where removable things pile up take ")),
                 qPrintable(got.text));
        QVERIFY(got.text.contains(QStringLiteral("\nWhat | Size | Path | How it can be removed\n")));
        QVERIFY2(QRegularExpression(QStringLiteral("\\nTemporary files \\| (at least )?[0-9.]+ [KMGT]?B \\| [^|]+ \\| safe to delete what is inside"))
                     .match(got.text).hasMatch(), qPrintable(got.text));
        if (qEnvironmentVariableIsSet("HEXCORE_DISK_BENCH"))
            qInfo().noquote() << got.text;
    }

    void cuantoTardaUnaCarpetaDeVerdad() {
        const QString path = qEnvironmentVariable("HEXCORE_DISK_BENCH");
        if (path.isEmpty())
            QSKIP("sin HEXCORE_DISK_BENCH");
        DiskExplorer tool;
        // Con otra herramienta, el tope de verdad: se mide lo que da tiempo.
        if (!qEnvironmentVariableIsSet("HEXCORE_DISK_BENCH_TOOL"))
            tool.setBudgetMs(600000);
        QElapsedTimer clock;
        clock.start();
        ToolResult got;
        bool done = false;
        connect(&tool, &DiskExplorer::finished, this, [&](const ToolResult& result) { got = result; done = true; });
        ToolCall call;
        call.id = QStringLiteral("b");
        // Qué se mide: folder_sizes, o lo que diga HEXCORE_DISK_BENCH_TOOL.
        call.name = qEnvironmentVariable("HEXCORE_DISK_BENCH_TOOL", QStringLiteral("folder_sizes"));
        call.arguments = {{"path", path}};
        tool.run(call, {});
        QTRY_VERIFY_WITH_TIMEOUT(done, 600000);
        qInfo().noquote() << clock.elapsed() << "ms\n" << got.text;
    }

    // Un recorrido que tarda demasiado devuelve lo que lleva y lo dice.
    void pasadoElTopeDiceQueEstaAMedias() {
        QTemporaryDir dir;
        fill(dir);
        DiskExplorer tool;
        tool.setBudgetMs(-1);
        ToolResult result = runTool(tool, "folder_sizes", {{"path", dir.path()}});
        QVERIFY(!result.failed);
        QVERIFY2(result.text.contains(QStringLiteral("at least 0 B | 0 | sub/")), qPrintable(result.text));
        QVERIFY(result.text.contains(QStringLiteral("it took too long and was stopped")));
        result = runTool(tool, "find_files", {{"path", dir.path()}});
        QVERIFY2(result.text.startsWith(QStringLiteral("At least 0 files")), qPrintable(result.text));
        // Una cancelada ya no entrega nada.
        tool.setBudgetMs(20000);
        QSignalSpy finished(&tool, &DiskExplorer::finished);
        ToolCall call;
        call.id = QStringLiteral("c2");
        call.name = QStringLiteral("folder_sizes");
        call.arguments = {{"path", dir.path()}};
        tool.run(call, {});
        tool.cancel();
        QTest::qWait(300);
        QCOMPARE(finished.count(), 0);
    }
};

QTEST_MAIN(ChatSessionAgentTest)
#include "test_chat_session_agent.moc"
