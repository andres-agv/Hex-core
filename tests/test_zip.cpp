// Empaquetar en un ZIP: el agente, lo que hay en el equipo (`pack_files`), y el
// chat, lo que escribe el modelo y lo que ya salió en la conversación
// (`create_zip`). Con el motor de mentira, que hace las llamadas que se le digan.
#include <QDir>
#include <QDirIterator>
#include <QJsonDocument>
#include <QProcess>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QtEndian>

#include "chat_session_fixture.hpp"
#include "hexcore/file_packer.hpp"

using namespace hexcore;

namespace {

quint16 u16(const QByteArray& b, qsizetype at) {
    return qFromLittleEndian<quint16>(b.constData() + at);
}
quint32 u32(const QByteArray& b, qsizetype at) {
    return qFromLittleEndian<quint32>(b.constData() + at);
}

// Descomprime lo de un ZIP: `qUncompress` lo quiere con la cabecera y la suma
// de zlib, que un ZIP no lleva.
QByteArray inflated(const QByteArray& raw, const QByteArray& expected, quint32 size) {
    quint32 a = 1, b = 0;
    for (const char c : expected) {
        a = (a + quint8(c)) % 65521;
        b = (b + a) % 65521;
    }
    char length[4], sum[4];
    qToBigEndian<quint32>(size, length);
    qToBigEndian<quint32>((b << 16) | a, sum);
    return qUncompress(QByteArray(length, 4) + QByteArray("\x78\x9c", 2) + raw + QByteArray(sum, 4));
}

// Lo que lleva el índice de un ZIP: por nombre, lo comprimido y su tamaño.
struct Packed {
    QByteArray bytes;
    quint16 method = 0;
    quint32 size = 0;
    // Si lleva exactamente eso.
    bool holds(const QByteArray& data) const {
        return size == quint32(data.size()) && (method == 0 ? bytes == data : inflated(bytes, data, size) == data);
    }
};

QMap<QString, Packed> entriesOf(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray zip = file.readAll();
    QMap<QString, Packed> out;
    const qsizetype end = zip.size() - 22;
    if (end < 0 || u32(zip, end) != 0x06054b50)
        return {};
    qsizetype at = u32(zip, end + 16);
    for (int i = 0; i < u16(zip, end + 10); ++i) {
        if (u32(zip, at) != 0x02014b50)
            return {};
        const quint16 length = u16(zip, at + 28);
        const qsizetype local = u32(zip, at + 42);
        Packed entry;
        entry.method = u16(zip, at + 10);
        entry.size = u32(zip, at + 24);
        entry.bytes = zip.mid(local + 30 + u16(zip, local + 26) + u16(zip, local + 28), u32(zip, at + 20));
        out.insert(QString::fromUtf8(zip.mid(at + 46, length)), entry);
        at += 46 + length;
    }
    return out;
}

bool write(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size();
}

// Un ZIP a mano, sin comprimir y con los nombres que se le digan, buenos o malos.
QByteArray stored(const QList<QPair<QByteArray, QByteArray>>& files) {
    const auto n16 = [](quint32 v) { return QByteArray(1, char(v)) + char(v >> 8); };
    const auto n32 = [&](quint32 v) { return n16(v & 0xffff) + n16(v >> 16); };
    QByteArray out, index;
    for (const auto& [name, data] : files) {
        quint32 crc = 0xffffffff;
        for (const char c : data) {
            crc ^= quint8(c);
            for (int k = 0; k < 8; ++k)
                crc = (crc & 1) ? 0xedb88320u ^ (crc >> 1) : crc >> 1;
        }
        const QByteArray head = n16(20) + n16(0x0800) + n16(0) + n32(0x00210000) + n32(~crc) + n32(quint32(data.size())) +
                                n32(quint32(data.size())) + n16(quint32(name.size())) + n16(0);
        index += QByteArray("PK\x01\x02") + n16(20) + head + n16(0) + n16(0) + n16(0) + n32(0) + n32(quint32(out.size())) + name;
        out += QByteArray("PK\x03\x04") + head + name + data;
    }
    const quint32 start = quint32(out.size());
    return out + index + QByteArray("PK\x05\x06") + n32(0) + n16(quint32(files.size())) + n16(quint32(files.size())) +
           n32(quint32(index.size())) + n32(start) + n16(0);
}

ToolResult pack(const QJsonObject& arguments) {
    FilePacker tool;
    QSignalSpy done(&tool, &ChatTool::finished);
    ToolCall call;
    call.name = QStringLiteral("pack_files");
    call.arguments = arguments;
    tool.run(call, {});
    if (done.isEmpty())
        done.wait(30000);
    return done.isEmpty() ? ToolResult() : done.first().first().value<ToolResult>();
}

QString calls(const QJsonArray& list) {
    return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}
QJsonObject callTo(const char* name, const QJsonObject& arguments) {
    return {{"name", QLatin1String(name)}, {"arguments", arguments}};
}

bool say(ChatSession& chat, const QString& text) {
    chat.send(text);
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000);
}

QVariantList filesAt(ChatSession& chat, int row) {
    return chat.messages()->index(row).data(MessageModel::FilesRole).toList();
}

}

class ZipTest : public QObject {
    Q_OBJECT
private slots:
    // --- El agente ---

    // Una carpeta entera y un fichero suelto; los originales, como estaban.
    void empaquetaCarpetasYFicheros() {
        const QTemporaryDir dir;
        const QByteArray text = QByteArray("hola, ñandú\n").repeated(500);
        QVERIFY(write(dir.filePath("proyecto/src/año.txt"), text));
        QVERIFY(write(dir.filePath("proyecto/vacío.txt"), ""));
        QVERIFY(write(dir.filePath("notas.md"), "# Notas\n"));
        const ToolResult got = pack({{"paths", QJsonArray{dir.filePath("proyecto"), dir.filePath("notas.md")}}});
        QVERIFY2(!got.failed, qPrintable(got.text));
        const QString zip = dir.filePath("proyecto.zip");
        QVERIFY2(got.text.startsWith(QStringLiteral("Packed 3 files")), qPrintable(got.text));
        const auto entries = entriesOf(zip);
        QCOMPARE(entries.keys(), QStringList({"notas.md", QStringLiteral("proyecto/src/año.txt"), QStringLiteral("proyecto/vacío.txt")}));
        const Packed big = entries.value(QStringLiteral("proyecto/src/año.txt"));
        QCOMPARE(big.method, quint16(8));
        QVERIFY(big.bytes.size() < text.size() / 10);
        QVERIFY(big.holds(text));
        QVERIFY(entries.value(QStringLiteral("proyecto/vacío.txt")).holds({}));
        QVERIFY(entries.value(QStringLiteral("notas.md")).holds("# Notas\n"));
        QCOMPARE(got.extra.value("file").toObject().value("name").toString(), QStringLiteral("proyecto.zip"));
        QCOMPARE(QFileInfo(dir.filePath("proyecto/src/año.txt")).size(), qint64(text.size()));
        QVERIFY(QDir(dir.path()).entryList({"*.hex-partial"}, QDir::Files | QDir::Hidden).isEmpty());
    }

    // Nunca pisa el que ya está: otro nombre, y se dice.
    void noPisaElQueYaEsta() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "a"));
        QVERIFY(write(dir.filePath("fuera/copia.zip"), "el de antes"));
        const ToolResult got = pack({{"paths", dir.filePath("a.txt")}, {"zip", dir.filePath("fuera/copia.zip")}});
        QVERIFY2(!got.failed, qPrintable(got.text));
        QVERIFY2(got.text.contains(QStringLiteral("already a copia.zip")), qPrintable(got.text));
        QCOMPARE(QFileInfo(dir.filePath("fuera/copia.zip")).size(), 11);
        QVERIFY(entriesOf(dir.filePath("fuera/copia (1).zip")).value("a.txt").holds("a"));
    }

    // Dentro de lo que empaqueta: no se mete a sí mismo. Y lo que se deja fuera, fuera.
    void dejaFueraLoQueSeLeDice() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("web/index.html"), "<html>"));
        QVERIFY(write(dir.filePath("web/node_modules/x/y.js"), "y"));
        const ToolResult got = pack({{"paths", QJsonArray{dir.filePath("web")}}, {"zip", dir.filePath("web")},
                                     {"exclude", QJsonArray{"node_modules"}}});
        QVERIFY2(!got.failed, qPrintable(got.text));
        QCOMPARE(entriesOf(dir.filePath("web/web.zip")).keys(), QStringList{"web/index.html"});
        QVERIFY2(got.text.contains(QStringLiteral("1 files were left out")), qPrintable(got.text));
    }

    void dosConElMismoNombre() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a/nota.txt"), "uno"));
        QVERIFY(write(dir.filePath("b/nota.txt"), "dos"));
        const ToolResult got = pack({{"paths", QJsonArray{dir.filePath("a/nota.txt"), dir.filePath("b/nota.txt")}},
                                     {"zip", dir.filePath("notas.zip")}});
        QVERIFY2(!got.failed, qPrintable(got.text));
        const auto entries = entriesOf(dir.filePath("notas.zip"));
        QVERIFY(entries.value("nota.txt").holds("uno"));
        QVERIFY(entries.value("2 nota.txt").holds("dos"));
    }

    void loQueNoSePuede() {
        const QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("vacia"));
        QVERIFY(write(dir.filePath("a.txt"), "a"));
        QVERIFY(pack({}).failed);
        QVERIFY(pack({{"paths", QJsonArray{dir.filePath("no-esta")}}}).failed);
        QVERIFY(pack({{"paths", QJsonArray{"a.txt"}}}).failed);
        QVERIFY(pack({{"paths", QJsonArray{dir.filePath("vacia")}}}).failed);
        QVERIFY(pack({{"paths", QJsonArray{QDir::rootPath()}}}).failed);
#ifdef Q_OS_WIN
        QVERIFY(pack({{"paths", QJsonArray{dir.filePath("a.txt")}}, {"zip", "C:/Windows/hex-prueba.zip"}}).failed);
        QVERIFY(!QFileInfo::exists("C:/Windows/hex-prueba.zip"));
#endif
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{"a.txt"});
    }

    // Uno que no cabe de una vez en memoria va a trozos, con otro detrás.
    void unFicheroMuyGrande() {
        const QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("g"));
        QFile big(dir.filePath("g/disco.img"));
        QVERIFY(big.open(QIODevice::WriteOnly));
        QVERIFY(big.resize(129LL * 1024 * 1024));
        big.close();
        QVERIFY(write(dir.filePath("g/z.txt"), "detrás"));
        const ToolResult got = pack({{"paths", QJsonArray{dir.filePath("g")}}});
        QVERIFY2(!got.failed, qPrintable(got.text));
        const auto entries = entriesOf(dir.filePath("g.zip"));
        QCOMPARE(entries.value("g/disco.img").size, quint32(129 * 1024 * 1024));
        QCOMPARE(entries.value("g/disco.img").method, quint16(0));
        QVERIFY(entries.value("g/z.txt").holds("detrás"));
    }

    // Parado a medias no deja nada, y lo dice.
    void pararNoDejaNada() {
        const QTemporaryDir dir;
        for (int i = 0; i < 300; ++i)
            QVERIFY(write(dir.filePath(QStringLiteral("p/%1.txt").arg(i)), QByteArray(20000, char('a' + i % 20))));
        FilePacker tool;
        QSignalSpy done(&tool, &ChatTool::finished);
        ToolCall call;
        call.name = QStringLiteral("pack_files");
        call.arguments = {{"paths", QJsonArray{dir.filePath("p")}}};
        tool.run(call, {});
        QVERIFY(tool.performing());
        tool.wrapUp();
        QVERIFY(done.size() == 1 || done.wait(10000));
        const ToolResult got = done.first().first().value<ToolResult>();
        QVERIFY(got.failed);
        QVERIFY2(got.text.contains(QStringLiteral("stopped")), qPrintable(got.text));
        QVERIFY(!tool.performing());
        QVERIFY(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }

    // En el modo agente está siempre, sin elegirla, y no pregunta.
    void elAgenteEmpaquetaSinPreguntar() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("t/a.txt"), "a"));
        ChatSession chat;
        chat.setMode(QStringLiteral("agent"));
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        QVERIFY(startReady(chat, withTools(calls({callTo("pack_files", {{"paths", QJsonArray{dir.filePath("t")}}})}))));
        QVERIFY(say(chat, QStringLiteral("empaqueta la carpeta t")));
        QVERIFY(entriesOf(dir.filePath("t.zip")).value("t/a.txt").holds("a"));
        QVERIFY(asked.isEmpty());
        QCOMPARE(filesAt(chat, 1).size(), 1);
        QVERIFY(filesAt(chat, 1).first().toMap().value("local").toBool());
    }

    // --- El chat ---

    // Una web de varios ficheros, con un PDF hecho de su Markdown.
    void elChatCreaUnProyecto() {
        const QTemporaryDir dir;
        const QJsonArray files{QJsonObject{{"name", "index.html"}, {"content", "```html\n<h1>Hola</h1>\n```"}},
                               QJsonObject{{"name", "../css\\estilo.css"}, {"content", "h1 { color: red }"}},
                               QJsonObject{{"name", "guía.pdf"}, {"content", "# Guía\n\nTexto."}}};
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(calls({callTo("create_zip", {{"name", "mi web.zip"}, {"files", files}})}))));
        QVERIFY(say(chat, QStringLiteral("hazme una web en un zip")));
        QCOMPARE(filesAt(chat, 1).size(), 1);
        const QVariantMap file = filesAt(chat, 1).first().toMap();
        QCOMPARE(file.value("name").toString(), QStringLiteral("mi web.zip"));
        QSignalSpy saved(&chat, &ChatSession::sourceSaved);
        chat.saveDocument(file, QUrl::fromLocalFile(dir.filePath("mi web.zip")));
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved.first().at(2).toString(), QString());
        const auto entries = entriesOf(dir.filePath("mi web.zip"));
        QCOMPARE(entries.keys(), QStringList({"css/estilo.css", QStringLiteral("guía.pdf"), "index.html"}));
        QVERIFY(entries.value("index.html").holds("<h1>Hola</h1>"));
        QVERIFY(entries.value("css/estilo.css").holds("h1 { color: red }"));
        QVERIFY(entries.value(QStringLiteral("guía.pdf")).size > 500);
        // También para verlo o bajarlo desde el móvil.
        QVERIFY(!entriesOf(chat.previewDocument(file)).isEmpty());
    }

    // Lo que ya se hizo en la conversación y lo de la mesa, sin escribirlo otra vez.
    void elChatEmpaquetaLoYaHecho() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("capítulo.md"), "# Uno\n"));
        ChatSession chat;
        QCOMPARE(chat.desk()->add(dir.filePath("capítulo.md")), QString());
        QVERIFY(startReady(chat, withTools(calls(
            {callTo("create_document", {{"name", "carta"}, {"format", "md"}, {"content", "vieja"}}),
             callTo("create_document", {{"name", "carta"}, {"format", "md"}, {"content", "nueva"}}),
             callTo("create_zip", {{"name", "todo"}, {"include", QJsonArray{"all"}},
                                   {"files", QJsonArray{QJsonObject{{"name", "léeme.txt"}, {"content", "leer"}}}}})}))));
        QVERIFY(say(chat, QStringLiteral("escribe la carta y empaquétalo todo")));
        const QVariantMap file = filesAt(chat, 1).last().toMap();
        QCOMPARE(file.value("name").toString(), QStringLiteral("todo.zip"));
        const auto entries = entriesOf(chat.previewDocument(file));
        QCOMPARE(entries.keys(), QStringList({QStringLiteral("capítulo.md"), "carta.md", QStringLiteral("léeme.txt")}));
        QVERIFY(entries.value("carta.md").holds("nueva\n"));
        QVERIFY(entries.value(QStringLiteral("capítulo.md")).holds("# Uno\n"));
    }

    // Lo que no está se dice, con lo que sí hay, y no sale ninguna ficha.
    void loQueNoEstaNoSeInventa() {
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(calls({callTo("create_zip", {{"name", "x"}, {"include", QJsonArray{"informe.pdf"}}})}))));
        QVERIFY(say(chat, QStringLiteral("empaqueta el informe")));
        QVERIFY(filesAt(chat, 1).isEmpty());
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("does not have: informe.pdf. It has: nothing yet")),
                 qPrintable(textAt(chat, 1)));
    }


    // --- De la respuesta a la mesa ---

    void init() { QStandardPaths::setTestModeEnabled(true); }

    // Con el botón: ficheros de verdad, en una carpeta suya, listos para cambiar.
    void loCreadoPasaALaMesa() {
        const QJsonArray made{callTo("create_document", {{"name", "main.cpp"}, {"format", "code"}, {"content", "int main() {}"}}),
                              callTo("create_document", {{"name", "Makefile"}, {"format", "code"}, {"content", "all:\n\tg++ main.cpp"}}),
                              callTo("create_document", {{"name", "Guía"}, {"format", "pdf"}, {"content", "# Guía"}})};
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(calls(made))));
        QVERIFY(say(chat, QStringLiteral("hazme un programa")));
        const QVariantMap done = chat.toDesk(filesAt(chat, 1));
        const QDir folder(done.value("folder").toString());
        const auto clean = qScopeGuard([&] { QDir(folder).removeRecursively(); });
        QCOMPARE(done.value("error").toString(), QString());
        QCOMPARE(done.value("count").toInt(), 3);
        QCOMPARE(folder.entryList(QDir::Files, QDir::Name), QStringList({QStringLiteral("Guía.md"), "Makefile", "main.cpp"}));
        QCOMPARE(chat.desk()->count(), 3);
        QFile code(folder.filePath("Makefile"));
        QVERIFY(code.open(QIODevice::ReadOnly));
        QCOMPARE(code.readAll(), QByteArray("all:\n\tg++ main.cpp\n"));
        code.close();
        // Otra vez, igual: ni se repiten ni guardan versión. Con cambios, se pone
        // al día el que está y se guarda el de antes.
        const QString main = folder.filePath("main.cpp");
        const qsizetype before = chat.desk()->versions(main).size();   // las de otra pasada, en la misma ruta
        chat.toDesk(filesAt(chat, 1));
        QCOMPARE(chat.desk()->count(), 3);
        QCOMPARE(chat.desk()->versions(main).size(), before);
        QVariantMap newer = filesAt(chat, 1).first().toMap();
        newer["content"] = "int main() { return 1; }";
        QCOMPARE(chat.toDesk({newer}).value("error").toString(), QString());
        QCOMPARE(chat.desk()->count(), 3);
        QCOMPARE(chat.desk()->versions(main).size(), qMin<qsizetype>(before + 1, 50));   // no guarda más
        // La mesa de otra conversación, en otra carpeta.
        ChatSession other;
        const QVariantMap second = other.toDesk(filesAt(chat, 1));
        const auto cleanToo = qScopeGuard([&] { QDir(second.value("folder").toString()).removeRecursively(); });
        QVERIFY(second.value("folder").toString() != done.value("folder").toString());
    }

    // Pidiéndoselo al modelo, y en el mensaje siguiente ya puede cambiarlos.
    void elModeloLosPasaALaMesa() {
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(calls({callTo("create_document", {{"name", "a.py"}, {"format", "code"}, {"content", "x = 1"}}),
                                                  callTo("to_desk", {{"files", QJsonArray{"otro.py"}}}),
                                                  callTo("to_desk", {{"files", QJsonArray{"all"}}})}))));
        QVERIFY(say(chat, QStringLiteral("hazlo y ponlo en la mesa")));
        QCOMPARE(chat.desk()->count(), 1);
        const QString path = chat.desk()->files().first();
        const auto clean = qScopeGuard([&] { QFileInfo(path).dir().removeRecursively(); });
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("you have not created otro.py in this conversation")),
                 qPrintable(textAt(chat, 1)));
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("There is: a.py.")));
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("On the desk now: a.py.")));
        QVERIFY(say(chat, QStringLiteral("cambia algo")));
        QVERIFY2(textAt(chat, 3).contains(QStringLiteral("desk_edit")), qPrintable(textAt(chat, 3)));
    }

    // --- Un ZIP que manda la persona ---

    // Los que no son de fiar: nada sale de la carpeta, y de lo que falla no queda nada.
    void unZipMalintencionado() {
        const QTemporaryDir dir;
        const auto unpack = [&](const QString& zip) {
            FilePacker tool;
            QSignalSpy done(&tool, &ChatTool::finished);
            ToolCall call;
            call.name = QStringLiteral("unpack_zip");
            call.arguments = {{"zip", zip}, {"folder", dir.filePath("fuera")}};
            tool.run(call, {});
            if (done.isEmpty())
                done.wait(30000);
            return done.isEmpty() ? ToolResult() : done.first().first().value<ToolResult>();
        };
        const auto inside = [&] {
            QStringList out;
            QDirIterator it(dir.filePath("fuera"), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext())
                out.append(QDir(dir.filePath("fuera")).relativeFilePath(it.next()));
            out.sort();
            return out;
        };
        // Rutas que se salen, un disco, un nombre de dispositivo y uno repetido.
        QVERIFY(write(dir.filePath("malo.zip"), stored({{"../../fuera.txt", "a"}, {"C:\\Windows\\b.txt", "b"},
                                                        {"/etc/c.txt", "c"}, {"nul.txt", "d"}, {"x/E.txt", "e"}, {"x/e.txt", "f"}})));
        ToolResult got = unpack(dir.filePath("malo.zip"));
        QVERIFY2(!got.failed, qPrintable(got.text));
        QCOMPARE(inside(), QStringList({"malo/C/Windows/b.txt", "malo/_nul.txt", "malo/etc/c.txt", "malo/fuera.txt", "malo/x/E.txt"}));
        QVERIFY2(got.text.contains(QStringLiteral("1 entries were left out")), qPrintable(got.text));
        QVERIFY(!QFileInfo::exists(dir.filePath("fuera.txt")));
        QVERIFY(QDir(dir.filePath("fuera/malo")).removeRecursively());
        // Dice que ocupa menos de lo que trae, otra suma, cortado y con contraseña.
        QByteArray lies = stored({{"a.txt", "hola"}});
        const qsizetype index = lies.indexOf("PK\x01\x02");
        lies[index + 24] = 2;
        QByteArray wrong = stored({{"b.txt", "bien"}, {"a.txt", "hola"}});
        wrong[wrong.indexOf("hola")] = 'H';
        QByteArray locked = stored({{"a.txt", "hola"}});
        locked[locked.indexOf("PK\x01\x02") + 8] = 1;
        for (const QByteArray& bytes : {lies, wrong, locked, stored({{"a.txt", "hola"}}).left(40), QByteArray("no es un zip")}) {
            QVERIFY(QFile::remove(dir.filePath("malo.zip")));
            QVERIFY(write(dir.filePath("malo.zip"), bytes));
            got = unpack(dir.filePath("malo.zip"));
            QVERIFY(got.failed);
            QVERIFY2(inside().isEmpty(), qPrintable(got.text));
        }
        QVERIFY(QDir(dir.filePath("fuera")).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    }

    // Ida y vuelta: lo empaquetado sale igual, comprimido o no.
    void loEmpaquetadoSaleIgual() {
        const QTemporaryDir dir;
        const QByteArray text = QByteArray("línea repetida\n").repeated(60000);
        QVERIFY(write(dir.filePath("p/a/largo.txt"), text));
        QVERIFY(write(dir.filePath("p/vacío.txt"), ""));
        QVERIFY(write(dir.filePath("p/corto.txt"), "x"));
        QVERIFY(!pack({{"paths", QJsonArray{dir.filePath("p")}}}).failed);
        FilePacker tool;
        QSignalSpy done(&tool, &ChatTool::finished);
        ToolCall call;
        call.name = QStringLiteral("unpack_zip");
        call.arguments = {{"zip", dir.filePath("p.zip")}};
        tool.run(call, {});
        QVERIFY(!done.isEmpty() || done.wait(30000));
        const ToolResult got = done.first().first().value<ToolResult>();
        QVERIFY2(!got.failed, qPrintable(got.text));
        // Ya hay una carpeta «p»: va en otra.
        QFile largo(dir.filePath("p (2)/a/largo.txt"));
        QVERIFY2(largo.open(QIODevice::ReadOnly), qPrintable(got.text));
        QCOMPARE(largo.readAll(), text);
        QCOMPARE(QFileInfo(dir.filePath("p (2)/vacío.txt")).size(), 0);
        QVERIFY(QFileInfo::exists(dir.filePath("p (2)/vacío.txt")));
    }

#ifdef Q_OS_WIN
    // Uno hecho con Windows, que pone los nombres con «\\» y los tamaños detrás.
    void unoHechoConWindows() {
        const QTemporaryDir dir;
        const QByteArray text = QByteArray("hola\n").repeated(5000);
        QVERIFY(write(dir.filePath("p/src/a.txt"), text));
        QCOMPARE(QProcess::execute("powershell", {"-NoProfile", "-Command",
                                                  QStringLiteral("Compress-Archive -Path '%1' -DestinationPath '%2'")
                                                      .arg(dir.filePath("p"), dir.filePath("w.zip"))}), 0);
        ChatSession chat;
        QSignalSpy done(&chat, &ChatSession::zipOnDesk);
        chat.unpackToDesk(dir.filePath("w.zip"));
        QVERIFY(done.wait(10000));
        QCOMPARE(done.first().first().toString(), QString());
        QCOMPARE(chat.desk()->count(), 1);
        const QString path = chat.desk()->files().first();
        const auto clean = qScopeGuard([&] { QFileInfo(path).dir().removeRecursively(); QDir().rmdir(QFileInfo(path + "/../..").canonicalFilePath()); });
        QVERIFY(path.endsWith(QStringLiteral("/src/a.txt")));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), text);
        file.close();
    }
#endif

    // Se adjunta: el modelo ve la lista, lo pasa a la mesa y en el mismo mensaje
    // lo lee y lo cambia. Al volver a empaquetar, con sus carpetas y sus imágenes.
    void unProyectoAdjunto() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("juego.zip"),
                      stored({{"juego/src/main.cpp", "int main() { return 1; }\n"}, {"juego/src/ui/index.js", "a\n"},
                              {"juego/web/index.js", "b\n"}, {"juego/logo.png", QByteArray("\x89PNG\0\0", 6)},
                              {"juego/node_modules/x/index.js", "c\n"}, {"juego/README.md", "# Juego\n"}})));
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(calls(
            {callTo("to_desk", {{"files", QJsonArray{"juego.zip"}}}),
             callTo("desk_read", {{"file", "src/main.cpp"}}),
             callTo("desk_edit", {{"file", "main.cpp"}, {"old_text", "return 1;"}, {"new_text", "return 0;"}}),
             callTo("create_zip", {{"name", "juego"}, {"include", QJsonArray{"all"}}})}))));
        chat.send(QStringLiteral("que devuelva 0 y dámelo en un zip"), {}, {dir.filePath("juego.zip")});
        QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000));
        QVERIFY(!chat.desk()->isEmpty());
        const QDir folder = QFileInfo(chat.desk()->files().first()).dir();
        const auto clean = qScopeGuard([&] { QDir(folder).removeRecursively(); });
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("6 files, ")) && prompt.contains(QStringLiteral("- juego/src/main.cpp (25 B)")),
                 qPrintable(prompt));
        QCOMPARE(chat.desk()->count(), 4);   // ni la imagen ni las dependencias
        QCOMPARE(QFileInfo(chat.desk()->files().first()).fileName(), QStringLiteral("README.md"));
        QVERIFY(QFileInfo::exists(folder.filePath("logo.png")));
        QCOMPARE(chat.desk()->label(folder.filePath("web/index.js")), QStringLiteral("web/index.js"));
        QCOMPARE(chat.desk()->find(QStringLiteral("ui/index.js")), folder.filePath("src/ui/index.js"));
        QFile code(folder.filePath("src/main.cpp"));
        QVERIFY(code.open(QIODevice::ReadOnly));
        QCOMPARE(code.readAll(), QByteArray("int main() { return 0; }\n"));
        code.close();
        const auto entries = entriesOf(chat.previewDocument(filesAt(chat, 1).last().toMap()));
        QCOMPARE(entries.keys(), QStringList({"README.md", "logo.png", "node_modules/x/index.js", "src/main.cpp",
                                              "src/ui/index.js", "web/index.js"}));
        QVERIFY(entries.value("src/main.cpp").holds("int main() { return 0; }\n"));
    }

    // Al reabrir la conversación aún sabe dónde estaba el ZIP; y si ya no está, lo dice.
    void elZipAdjuntoSeRecuerda() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("p.zip"), stored({{"a.txt", "hola\n"}})));
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        qint64 id = 0;
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, withTools("[]")));
            chat.send(QStringLiteral("mira"), {}, {dir.filePath("p.zip")});
            QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000));
            QVERIFY(chat.desk()->isEmpty());   // sin pedirlo, no se descomprime
            id = chat.currentConversation();
        }
        for (const bool there : {true, false}) {
            if (!there)
                QVERIFY(QFile::remove(dir.filePath("p.zip")));
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(startReady(chat, withTools(calls({callTo("to_desk", {{"files", QJsonArray{"p.zip"}}})}))));
            chat.openConversation(id);
            chat.desk()->open(0);
            QVERIFY(say(chat, QStringLiteral("descomprímelo")));
            QCOMPARE(chat.desk()->count(), there ? 1 : 0);
            if (there)
                QVERIFY(QFileInfo(chat.desk()->files().first()).dir().removeRecursively());
            else
                QVERIFY(textAt(chat, chat.messages()->rowCount() - 1).contains(QStringLiteral("ask them to attach it again")));
        }
    }

    // Soltado en la mesa, sin pasar por el modelo.
    void unZipEnLaMesa() {
        const QTemporaryDir dir;
        QVERIFY(write(dir.filePath("p.zip"), stored({{"a.txt", "hola\n"}, {"b/c.py", "x\n"}})));
        QVERIFY(write(dir.filePath("roto.zip"), "nada"));
        ChatSession chat;
        QSignalSpy done(&chat, &ChatSession::zipOnDesk);
        chat.unpackToDesk(QUrl::fromLocalFile(dir.filePath("p.zip")).toString());
        QVERIFY(done.wait(10000));
        QCOMPARE(done.takeFirst().first().toString(), QString());
        QCOMPARE(chat.desk()->count(), 2);
        QVERIFY(QFileInfo(chat.desk()->files().first()).dir().removeRecursively());
        chat.unpackToDesk(dir.filePath("roto.zip"));
        QVERIFY(done.wait(10000));
        QVERIFY(done.first().first().toString().contains(QStringLiteral("roto.zip")));
    }

    // Un proyecto de más de ocho ficheros sale entero.
    void unProyectoDeMuchosFicheros() {
        QJsonArray made;
        for (int i = 0; i < 12; ++i)
            made.append(callTo("create_document", {{"name", QStringLiteral("f%1.h").arg(i)}, {"format", "code"}, {"content", "// x"}}));
        ChatSession chat;
        QVERIFY(startReady(chat, withTools(calls(made))));
        QVERIFY(say(chat, QStringLiteral("hazme un programa")));
        QCOMPARE(filesAt(chat, 1).size(), 12);
    }
};

QTEST_MAIN(ZipTest)
#include "test_zip.moc"
