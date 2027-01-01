// La mesa de trabajo en el modo agente (agent_desk, project_notes): se llena con lo que
// crea y con lo que ya hay en el ordenador, sigue lo que cambian los comandos, y el plan
// y las notas se guardan en el proyecto y vuelven al modelo cuando ya no los tiene.
#include "../core/src/code_outline.hpp"
#include "../core/src/project_files.hpp"
#include "../core/src/project_notes.hpp"
#include "chat_session_fixture.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

using namespace hexcore::detail;
using hexcore::Desk;

namespace {

QJsonObject call(const QString& name, const QJsonObject& arguments) { return {{"name", name}, {"arguments", arguments}}; }

QJsonObject step(const QString& text, const QString& status, const QString& result = {}) {
    return {{"step", text}, {"status", status}, {"check", "releerlo"}, {"result", result}};
}
QJsonObject plan(const QJsonArray& steps) { return call("update_plan", {{"steps", steps}}); }
QJsonObject note(const QString& text) { return call("save_note", {{"note", text}}); }
QJsonObject command(const QString& windows, const QString& posix) {
#ifdef Q_OS_WIN
    Q_UNUSED(posix);
    return call("run_command", {{"command", windows}, {"why", "Prueba."}});
#else
    Q_UNUSED(windows);
    return call("run_command", {{"command", posix}, {"why", "Prueba."}});
#endif
}

QString script(const QJsonArray& calls) { return QString::fromUtf8(QJsonDocument(calls).toJson(QJsonDocument::Compact)); }

bool agent(ChatSession& chat, const QJsonArray& calls, const QStringList& tools = {"files", "write_files", "run_command"}) {
    chat.setMode(QStringLiteral("agent"));
    chat.setAgentTools(tools);
    return startReady(chat, withTools(script(calls)));
}
bool asks(ChatSession& chat) {
    return QTest::qWaitFor([&] { return !chat.permission().isEmpty(); }, 10000);
}
bool ends(ChatSession& chat) {
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000);
}

QString textOf(const QString& path) {
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? QString::fromUtf8(in.readAll()).remove(QLatin1Char('\r')) : QString();
}
bool write(const QString& path, const QByteArray& bytes) {
    QFile out(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size();
}

}

class ChatSessionAgentDeskTest : public QObject {
    Q_OBJECT
private slots:
    // El fichero de las notas: cada apartado se cambia sin tocar lo demás.
    void elPlanYLasNotasVanEnSusApartados() {
        PlanTool::Step done{"Leer el código", "", "done", "tres ficheros"}, next{"Cambiar la pelota", "arranca", "in_progress", ""};
        const QString first = withPlan("# Plan y notas\n\nEsto es mío.\n", planText({done, next}, true));
        QCOMPARE(first, QStringLiteral("# Plan y notas\n\nEsto es mío.\n\n## Plan\n\n- [x] Leer el código: tres ficheros\n"
                                       "- [ ] Cambiar la pelota (en curso) (comprobar: arranca)\n"));
        QString noted = withNote(first, "Se prueba con npm start", true);
        QVERIFY2(noted.contains(QRegularExpression("\n## Notas\n\n- \\d{4}-\\d\\d-\\d\\d: Se prueba con npm start\n$")), qPrintable(noted));
        noted = withNote(noted, "Dos líneas\nde nota", true);
        QVERIFY2(noted.endsWith(QStringLiteral(": Dos líneas\n  de nota\n")), qPrintable(noted));
        QCOMPARE(noted.count(QStringLiteral("## Notas")), 1);
        // Un plan nuevo sustituye al de antes, y ni las notas ni lo de la persona cambian.
        next.status = "done";
        next.result = "se ve";
        const QString again = withPlan(noted, planText({next}, true));
        QVERIFY(!again.contains(QStringLiteral("Leer el código")) && again.contains(QStringLiteral("- [x] Cambiar la pelota: se ve\n\n## Notas\n")));
        QVERIFY(again.contains(QStringLiteral("Esto es mío.")) && again.endsWith(QStringLiteral("  de nota\n")));
        // Sin plan aún, va delante de las notas.
        const QString late = withPlan(withNote("# Notes\n", "x", false), "- [ ] y\n");
        QVERIFY(late.indexOf(QStringLiteral("## Plan")) < late.indexOf(QStringLiteral("## Notes")));
        // Lo que no cabe: el plan y las últimas notas, por líneas enteras.
        QString many = again;
        for (int i = 0; i < 100; ++i)
            many = withNote(many, QStringLiteral("nota número %1 con algo de texto").arg(i), true);
        const QString some = shortenedNotes(many, 1500);
        QVERIFY(some.size() < 1600 && some.contains(QStringLiteral("Cambiar la pelota")) && some.contains(QStringLiteral("nota número 99")));
        QVERIFY(!some.contains(QStringLiteral("nota número 5 ")) && some.contains(QStringLiteral("older notes are only in the file]\n- ")));
    }

    // Qué hay en un fichero de código, sin entender el lenguaje, y leer solo una parte.
    void loQueHayEnUnFicheroDeCodigo() {
        const QString cpp = QStringLiteral("#include <x>\n// # no es un título\nclass Mesa;\nstruct Hoja {\n    int n;\n};\n\n"
                                           "static const int kTope = 3;\nint sumar(int a, int b);\nint sumar(int a, int b) {\n"
                                           "    return hacer(a);\n}\n\nQString Mesa::abrir(const QString& x,\n                    int y) {\n"
                                           "    if (x) {\n    }\n}\n\nvoid Mesa::cerrar() {\n}\n\nMesa::Mesa() : m(1) {\n}\n");
        QCOMPARE(outline(cpp), QStringList({"Hoja", "sumar", "Mesa::abrir", "cerrar", "Mesa"}));
        int from = 0, to = 0;
        QVERIFY(outlined(cpp, "Mesa::abrir()", &from, &to));
        QCOMPARE(from, 14);
        QCOMPARE(to, 19);
        QVERIFY(outlined(cpp, "cerrar", &from, &to) && from == 20);
        QVERIFY(!outlined(cpp, "nada", &from, &to));
        QCOMPARE(outline("# nota\nimport x\nclass A(B):\n    def uno(self):\n        def dentro(): pass\nasync def dos():\n"),
                 QStringList({"A", "uno", "dos"}));
        QCOMPARE(outline("export function pinta(x) {\n}\nconst suma = (a, b) => a + b\nconst n = 3\n"), QStringList({"pinta", "suma"}));
        QCOMPARE(outline("pub(crate) fn leer<T>(x: T) {\nimpl Cosa {\n    pub fn otra() {\n"), QStringList({"leer", "Cosa", "otra"}));
    }

    // Un proyecto que no cabe en la mesa: un permiso para todo él, el mapa, y cada fichero
    // entra cuando se nombra. Lo que sale de compilar no cuenta, y de fuera no se coge nada.
    void unProyectoGrandeSeAbreEntero() {
        QTemporaryDir dir;
        const QString root = dir.filePath("motor");
        QVERIFY(write(root + "/leeme.md", "# Motor\n") && write(root + "/build-x/CMakeCache.txt", "x") &&
                write(root + "/build-x/generado.cpp", "aguja") && write(root + "/.git/hooks/pre-commit", "nada\n") && write(dir.filePath("fuera.cpp"), "int ajeno() {\n}\n"));
        for (int i = 0; i < 120; ++i)
            QVERIFY(write(QStringLiteral("%1/src/nucleo/f%2.cpp").arg(root).arg(i), QStringLiteral("int hace%1() {\n}\n").arg(i).toUtf8()));
        QVERIFY(write(root + "/src/main.cpp", "int main() {\n}\n") && write(root + "/tests/main.cpp", "int prueba() {\n}\n"));
        const ProjectFiles all = projectFiles(root);
        QCOMPARE(all.files.size(), 123);
        QCOMPARE(all.files.first(), QStringLiteral("leeme.md"));
        QCOMPARE(projectMap(all.files, 500), QStringLiteral("src/ (1), src/nucleo/ (120), tests/ (1)"));
        QCOMPARE(projectMap(all.files, 30), QStringLiteral("src/ (121), tests/ (1)"));

        ChatSession chat;
        QVERIFY(agent(chat, {call("desk_add", {{"path", root}}),
                             call("desk_edit", {{"file", "src/nucleo/f7.cpp"}, {"old_text", "hace7"}, {"new_text", "siete"}}),
                             call("desk_read", {{"file", "f9.cpp"}, {"section", "hace9"}}),
                             call("desk_read", {{"file", "main.cpp"}}),
                             call("desk_read", {{"file", "../fuera.cpp"}}),
                             call("desk_edit", {{"file", ".git/hooks/pre-commit"}, {"old_text", "nada"}, {"new_text", "algo"}}),
                             call("desk_add", {{"path", root + "/src/nucleo"}})}));
        chat.send(QStringLiteral("trabaja en el motor y enseña el prompt"));
        QVERIFY(asks(chat));
        QCOMPARE(chat.permission().value("items").toList().first().toMap().value("files").toInt(), 123);
        chat.answerPermission(true);
        QVERIFY(ends(chat));   // y no pregunta más
        // Los programas que Git ejecuta solo no entran en ese permiso.
        QVERIFY(textOf(root + "/.git/hooks/pre-commit") == QStringLiteral("nada\n") && !chat.desk()->has(root + "/.git/hooks/pre-commit"));
        QCOMPARE(textOf(root + "/src/nucleo/f7.cpp"), QStringLiteral("int siete() {\n}\n"));
        QVERIFY(chat.desk()->has(root + "/leeme.md") && chat.desk()->has(root + "/src/nucleo/f9.cpp"));
        QVERIFY(!chat.desk()->has(dir.filePath("fuera.cpp")));
        // Hay dos main.cpp: no elige por su cuenta.
        QVERIFY(!chat.desk()->has(root + "/src/main.cpp") && !chat.desk()->has(root + "/tests/main.cpp"));
        QVERIFY(chat.desk()->files().size() < 6);
        const QString index = chat.desk()->overview(3000, root);
        QVERIFY2(index.contains(QStringLiteral("- src/nucleo/f7.cpp (2 words)\n  siete")), qPrintable(index));
        // En otra conversación vuelve a preguntar, también por una parte de él.
        chat.newConversation();
        chat.send(QStringLiteral("otra vez"));
        for (int i = 0; i < 2; ++i) {
            QVERIFY(asks(chat));
            chat.answerPermission(false);
        }
        QVERIFY(ends(chat));
    }

    // Si no caben todos, dice cuántos quedan sin nombrar.
    // Un modelo que pide una y otra vez lo que no hay: se le dice y, si sigue, Hex lo para.
    void siNadaFuncionaSePara() {
        QJsonArray calls;
        for (int i = 1; i <= 12; ++i)
            calls.append(QJsonObject{{"name", "read_text_file"},
                                     {"arguments", QJsonObject{{"path", QDir::tempPath() + "/hex-no-existe.txt"}, {"from_line", QString::number(i * 100)}}}});
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"files"});
        QVERIFY(startReady(chat, withTools(QString::fromUtf8(QJsonDocument(calls).toJson(QJsonDocument::Compact)))));
        chat.send(QStringLiteral("lee eso"));
        QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 30000));
        const auto saved = store.messages(chat.currentConversation()).last();
        QCOMPARE(saved.note, QStringLiteral("kept_failing"));
        const QJsonArray rounds = QJsonDocument::fromJson(saved.tools.toUtf8()).array();
        QCOMPARE(rounds.size(), 12);
        QVERIFY(rounds.at(7)[0]["result"].toString().contains(QStringLiteral("your last 8 calls did not work")));
        // Y la conversación sigue, con la cuenta a cero (el de mentira repite su guion).
        chat.send(QStringLiteral("gracias"));
        QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 30000));
        QCOMPARE(store.messages(chat.currentConversation()).size(), 4);
        QCOMPARE(QJsonDocument::fromJson(store.messages(chat.currentConversation()).last().tools.toUtf8()).array().size(), 12);
    }

    // Tras un cambio se puede volver a buscar lo mismo, para ver que no queda ninguno; sin
    // cambios entre medias, no.
    void trasUnCambioSePuedeVolverAMirar() {
        QTemporaryDir dir;
        QFile file(dir.filePath("a.md"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("El tope es 300 MiB.\n") > 0);
        file.close();
        const QJsonObject search = call("search_in_files", {{"path", dir.path()}, {"text", "300 MiB"}});
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        QVERIFY(agent(chat, {search, search, call("desk_edit", {{"file", "a.md"}, {"old_text", "300"}, {"new_text", "500"}}), search}, {"files"}));
        chat.desk()->addAll({dir.filePath("a.md")});
        chat.send(QStringLiteral("súbelo a 500"));
        QVERIFY(QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 20000));
        const QJsonArray rounds =
            QJsonDocument::fromJson(store.messages(chat.currentConversation()).last().tools.toUtf8()).array();
        QCOMPARE(rounds.size(), 4);
        QVERIFY(rounds.at(0)[0]["result"].toString().contains("1: El tope es 300 MiB."));
        QVERIFY(rounds.at(1)[0]["result"].toString().contains("already made this same call"));
        QVERIFY2(!rounds.at(2)[0]["failed"].toBool(), qPrintable(rounds.at(2)[0]["result"].toString()));
        const QString again = rounds.at(3)[0]["result"].toString();
        QVERIFY2(again.contains("does not appear as written"), qPrintable(again));
    }

    void elIndiceDiceLosQueNoCaben() {
        QTemporaryDir dir;
        Desk desk;
        QStringList paths;
        for (int i = 0; i < 40; ++i) {
            paths.append(dir.filePath(QStringLiteral("fichero-%1.txt").arg(i)));
            QVERIFY(write(paths.last(), "hola"));
        }
        desk.addAll(paths);
        const QString index = desk.overview(800);
        QVERIFY(index.size() <= 800);
        const auto more = QRegularExpression("… and (\\d+) more files").match(index);
        QVERIFY2(more.hasMatch(), qPrintable(index));
        QCOMPARE(more.captured(1).toInt() + int(index.count(QStringLiteral("\n- fichero-"))), 40);
    }

    // La carpeta del proyecto: subiendo hasta la que tiene `.git`; en una de la persona no se deja nada.
    void laCarpetaDelProyecto() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("juego/src/ui/main.py"), "x"));
        const QString file = dir.filePath("juego/src/ui/main.py");
        QCOMPARE(projectFolderOf(file), QFileInfo(file).absolutePath());
        QVERIFY(QDir().mkpath(dir.filePath("juego/.git")));
        QCOMPARE(QDir(projectFolderOf(file)), QDir(dir.filePath("juego")));
        QVERIFY(projectFolderOf(QDir::homePath() + "/notas.txt").isEmpty());
        QVERIFY(projectFolderOf(Desk::homeFolder() + "/notas.txt").isEmpty());
    }

    // Lo que crea queda en la mesa y desde ahí lo cambia sin preguntar, con su versión. El
    // plan se escribe solo en el proyecto.
    void loQueCreaVaALaMesaYElPlanAlProyecto() {
        QTemporaryDir dir;
        const QString game = dir.filePath("juego/index.html");
        ChatSession chat;
        QVERIFY(agent(chat, {plan({step("Escribir el juego", "in_progress"), step("Repasarlo", "pending")}),
                             call("create_file", {{"path", game}, {"content", "<h1>Pong</h1>\n<p>rojo</p>\n"}}),
                             call("desk_edit", {{"file", "index.html"}, {"old_text", "rojo"}, {"new_text", "azul"}}),
                             plan({step("Escribir el juego", "done", "está"), step("Repasarlo", "done", "azul")})}));
        chat.send(QStringLiteral("hazme un juego y déjalo en la carpeta"));
        QVERIFY(asks(chat));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        // Solo preguntó por el fichero nuevo.
        QVERIFY2(textOf(game).contains(QStringLiteral("azul")), qPrintable(textAt(chat, 1)));
        QVERIFY(chat.desk()->has(game));
        QCOMPARE(chat.desk()->versions(game).size(), 1);
        const QString notes = dir.filePath("juego/HEX.md");
        QVERIFY(chat.desk()->has(notes));
        QCOMPARE(textOf(notes).count(QStringLiteral("- [x] ")), 2);
        QVERIFY(textOf(notes).startsWith(QStringLiteral("# Plan y notas\n")));
        const QString prompt = textAt(chat, 1);
        QVERIFY(prompt.contains(QStringLiteral("It is on the desk as index.html")));
        QVERIFY(!prompt.contains(QStringLiteral("desk_create")));
        // La ficha del cambio, para verlo y deshacerlo.
        const QVariantList cards = chat.messages()->index(1).data(MessageModel::CardsRole).toList();
        QVERIFY(std::any_of(cards.cbegin(), cards.cend(), [](const QVariant& c) { return c.toMap().value("kind") == QLatin1String("desk"); }));
    }

    // Una carpeta del ordenador: pregunta una vez, entra lo que se puede leer y, si ya se
    // trabajó en ella, vuelve lo que se apuntó entonces.
    void unaCarpetaDelOrdenadorALaMesa() {
        QTemporaryDir dir;
        const QString root = dir.filePath("juego");
        QVERIFY(write(root + "/src/pala.py", "alto = 80\n") && write(root + "/leeme.md", "# Juego\n"));
        QVERIFY(write(root + "/node_modules/x/x.md", "no") && write(root + "/foto.png", QByteArray(20, '\0')));
        QVERIFY(write(root + "/HEX.md", "# Plan y notas\n\n## Notas\n\n- 2026-12-01: La pala mide 80 a propósito\n"));
        const QJsonArray calls{call("desk_add", {{"path", root}}),
                               call("desk_edit", {{"file", "src/pala.py"}, {"old_text", "80"}, {"new_text", "90"}})};
        for (const bool allowed : {false, true}) {
            ChatSession chat;
            QVERIFY(agent(chat, calls, {"files"}));
            chat.send(QStringLiteral("haz la pala más alta"));
            QVERIFY(asks(chat));
            const QVariantMap item = chat.permission().value("items").toList().value(0).toMap();
            QCOMPARE(item.value("path").toString(), QDir::toNativeSeparators(root));
            QCOMPARE(item.value("files").toInt(), 3);
            chat.answerPermission(allowed);
            QVERIFY(ends(chat));
            const QString prompt = textAt(chat, 1);
            if (!allowed) {
                QCOMPARE(chat.desk()->count(), 0);
                QVERIFY(prompt.contains(QStringLiteral("Nothing was put on the desk")));
                QCOMPARE(textOf(root + "/src/pala.py"), QStringLiteral("alto = 80\n"));
                continue;
            }
            QCOMPARE(chat.desk()->count(), 3);
            QCOMPARE(textOf(root + "/src/pala.py"), QStringLiteral("alto = 90\n"));
            QVERIFY2(prompt.contains(QStringLiteral("leeme.md, src/pala.py")), qPrintable(prompt));
            QVERIFY(prompt.contains(QStringLiteral("La pala mide 80 a propósito")));
            QVERIFY(prompt.contains(QStringLiteral("The other 1 files")));
        }
    }

    // Ni el sistema, ni una carpeta de la persona entera, ni donde no hay nada que leer.
    void loQueNoPuedeIrALaMesa_data() {
        QTest::addColumn<QString>("path");
        QTest::newRow("sin ruta") << "juego";
        QTest::newRow("no está") << QDir::tempPath() + "/hex-no-existe-nunca";
        QTest::newRow("la carpeta de la persona") << QDir::homePath();
#ifdef Q_OS_WIN
        QTest::newRow("el sistema") << qEnvironmentVariable("SystemRoot") + "/System32/drivers/etc/hosts";
#else
        QTest::newRow("el sistema") << "/etc/hosts";
#endif
    }
    void loQueNoPuedeIrALaMesa() {
        QFETCH(QString, path);
        ChatSession chat;
        QVERIFY(agent(chat, {call("desk_add", {{"path", path}})}, {"files"}));
        chat.send(QStringLiteral("ponlo en la mesa"));
        QVERIFY(ends(chat));
        QVERIFY(chat.permission().isEmpty());
        QCOMPARE(chat.desk()->count(), 0);
        QVERIFY(textAt(chat, 1).contains(QStringLiteral("cannot be put on the desk")));
    }

    // Lo que un comando cambia o borra se ve en la mesa al acabar.
    void unComandoCambiaUnFicheroDeLaMesa() {
        QTemporaryDir dir;
        const QString kept = dir.filePath("uno.md"), gone = dir.filePath("dos.md");
        QVERIFY(write(kept, "una\n") && write(gone, "dos\n"));
        ChatSession chat;
        QVERIFY(agent(chat, {command(QStringLiteral("Set-Content '%1' 'una dos tres'; Remove-Item '%2'").arg(kept, gone),
                                     QStringLiteral("echo una dos tres > '%1'; rm '%2'").arg(kept, gone))}));
        QVERIFY(chat.desk()->add(kept).isEmpty() && chat.desk()->add(gone).isEmpty());
        QSignalSpy changed(chat.desk(), &Desk::fileChanged);
        chat.send(QStringLiteral("cámbialo"));
        QVERIFY(asks(chat));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(chat.desk()->files(), QStringList{kept});
        QCOMPARE(chat.desk()->index(0).data(Desk::WordsRole).toInt(), 3);
    }

    // Las notas van una vez con el mensaje, y otra solo si alguien cambia el fichero o si
    // se reabre la conversación, que ya no las lleva.
    void lasNotasVuelvenCuandoNoLasTiene() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.md"), "# A\n") && write(dir.filePath("HEX.md"), "## Notas\n\n- 2026-12-01: el puerto es el 8081\n"));
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        qint64 id = 0;
        const QString start = QStringLiteral("[Your plan and notes");
        {
            ChatSession chat;
            chat.setStore(&store);
            QVERIFY(agent(chat, {note("se arranca con npm start")}));
            chat.desk()->add(dir.filePath("a.md"));
            chat.send(QStringLiteral("sigue"));
            QVERIFY(ends(chat));
            QString prompt = textAt(chat, 1);
            QVERIFY2(prompt.contains(start) && prompt.contains(QStringLiteral("el puerto es el 8081")), qPrintable(prompt));
            QVERIFY(chat.desk()->has(dir.filePath("HEX.md")));   // la que ya había, a la mesa
            QVERIFY(textOf(dir.filePath("HEX.md")).contains(QStringLiteral(": se arranca con npm start\n")));
            chat.send(QStringLiteral("más"));
            QVERIFY(ends(chat));
            // El eco lleva dentro la respuesta anterior (el prompt de entonces): se mira lo nuevo.
            prompt = textAt(chat, 3);
            QVERIFY(!prompt.mid(prompt.lastIndexOf(QStringLiteral("<user>más"))).contains(start));
            QVERIFY(write(dir.filePath("HEX.md"), "## Notas\n\n- el puerto es ahora el 9090\n"));
            chat.send(QStringLiteral("otra"));
            QVERIFY(ends(chat));
            prompt = textAt(chat, 5);
            QVERIFY(prompt.mid(prompt.lastIndexOf(QStringLiteral("<user>otra"))).contains(QStringLiteral("9090")));
            id = chat.currentConversation();
        }
        ChatSession chat;
        chat.setStore(&store);
        // El eco dobla la conversación en cada mensaje: con 30.000 no cabe siempre.
        chat.setMode(QStringLiteral("agent"));
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "200000", "--tools"}));
        chat.openConversation(id);
        QCOMPARE(chat.desk()->count(), 2);
        chat.send(QStringLiteral("seguimos"));
        QVERIFY(ends(chat));
        const QString prompt = textAt(chat, 7);
        QVERIFY(prompt.mid(prompt.lastIndexOf(QStringLiteral("<user>seguimos"))).contains(QStringLiteral("9090")));
    }

    // Compactada la conversación, el modelo vuelve a tener lo que apuntó.
    void trasCompactarSigueTeniendoLasNotas() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.md"), "# A\n") && write(dir.filePath("HEX.md"), "## Notas\n\n- el puerto es el 8081\n"));
        ChatSession chat;
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"files"});
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "8192", "--chars-per-token", "3", "--tools", "--reply",
                                  QStringLiteral("respuesta larga ").repeated(60)}));
        chat.desk()->add(dir.filePath("a.md"));
        int sent = 0;
        while (chat.compactions() == 0 && sent < 30) {
            chat.send(QStringLiteral("mensaje %1 ").arg(sent++) + QStringLiteral("con relleno ").repeated(70));
            QVERIFY(ends(chat));
            QTest::qWait(30);
        }
        QTRY_COMPARE_WITH_TIMEOUT(chat.compactions(), 1, 5000);
        chat.send(QStringLiteral("enseña el prompt"));
        QVERIFY(ends(chat));
        const QString prompt = textAt(chat, 2 * sent + 1);
        QVERIFY2(prompt.contains(QStringLiteral("ficha 1 de la conversación")),
                 qPrintable(textAt(chat, 2 * sent + 1, MessageModel::NoteRole) + prompt));
        QVERIFY(!prompt.contains(QStringLiteral("mensaje 0 ")));
        QCOMPARE(prompt.count(QStringLiteral("el puerto es el 8081")), 1);
    }

    // Una nota sin proyecto: en su carpeta de Documentos/Hex. El plan solo no la hace.
    void sinProyectoElPlanNoDejaFicheros() {
        ChatSession chat;
        QVERIFY(agent(chat, {plan({step("Mirar", "done", "visto")})}, {"files"}));
        chat.send(QStringLiteral("mira el disco"));
        QVERIFY(ends(chat));
        QCOMPARE(chat.desk()->count(), 0);
        ChatSession other;
        QVERIFY(agent(other, {note("la impresora es la del pasillo")}, {"files"}));
        other.send(QStringLiteral("apunta esto"));
        QVERIFY(ends(other));
        QCOMPARE(other.desk()->count(), 1);
        QVERIFY(other.desk()->files().first().startsWith(QDir(kDeskHome.path()).absolutePath()));
    }

    // Sin ninguna herramienta puesta, lo que la persona pone en la mesa se puede cambiar.
    void sinHerramientasLaMesaVale() {
        QTemporaryDir dir;
        const QString path = dir.filePath("a.md");
        QVERIFY(write(path, "rojo\n"));
        ChatSession chat;
        QVERIFY(agent(chat, {call("desk_edit", {{"file", "a.md"}, {"old_text", "rojo"}, {"new_text", "azul"}})}, {}));
        QVERIFY(chat.desk()->add(path).isEmpty());
        chat.send(QStringLiteral("ponlo en azul"));
        QVERIFY(ends(chat));
        QCOMPARE(textOf(path), QStringLiteral("azul\n"));
    }

    // Un proyecto que ya está en el ordenador: que lo ponga en la mesa, lo cambie ahí,
    // apunte lo que toca y, en otra conversación, siga desde sus notas. Se lee, no se
    // exige. Solo con HEXCORE_RUNTIME y HEXCORE_MODEL.
    // En un proyecto grande de verdad: HEXCORE_PROJECT, una copia en la carpeta temporal (lo
    // que cambie se queda ahí), y HEXCORE_ASKS, un fichero con un encargo por línea.
    void unProyectoDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME"), model = qEnvironmentVariable("HEXCORE_MODEL");
        const QString root = QDir::cleanPath(qEnvironmentVariable("HEXCORE_PROJECT"));
        const QStringList asked = textOf(qEnvironmentVariable("HEXCORE_ASKS")).split('\n', Qt::SkipEmptyParts);
        if (runtime.isEmpty() || model.isEmpty() || asked.isEmpty())
            QSKIP("solo con HEXCORE_RUNTIME, HEXCORE_MODEL, HEXCORE_PROJECT y HEXCORE_ASKS");
        QVERIFY2(QFileInfo(root).canonicalFilePath().startsWith(QFileInfo(QDir::tempPath()).canonicalFilePath() + '/', Qt::CaseInsensitive),
                 "el modelo cambia los ficheros: solo una copia en la carpeta temporal");
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"files"});
        chat.start(runtime, model, {"--ctx", "20480"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 300000);
        for (const QString& said : asked) {
            chat.newConversation();
            QElapsedTimer clock;
            clock.start();
            chat.send(QStringLiteral("El proyecto está en %1. %2").arg(QDir::toNativeSeparators(root), said.trimmed()));
            const bool done = QTest::qWaitFor([&] {
                if (!chat.permission().isEmpty())
                    answerRealModel(chat);
                return chat.state() == ChatSession::State::Ready;
            }, 900000);
            if (!done) {
                chat.stop();
                (void)QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 30000);
            }
            QStringList used;
            for (const QJsonValue& round : QJsonDocument::fromJson(store.messages(chat.currentConversation()).last().tools.toUtf8()).array())
                for (const QJsonValue& one : round.isArray() ? round.toArray() : QJsonArray{round})
                    used.append(one["name"].toString() + (one["failed"].toBool() ? " (falla) " : " ") +
                                QString::fromUtf8(QJsonDocument(one["arguments"].toObject()).toJson(QJsonDocument::Compact)).left(220) +
                                (one["failed"].toBool() ? "\n      -> " + one["result"].toString().simplified().left(160) : QString()));
            qInfo().noquote() << "\n>" << said << "\n" << clock.elapsed() / 1000 << "s" << (done ? "" : "SIN ACABAR") << used.size()
                              << "llamadas\n " << used.join("\n  ") << "\nCONTESTA:"
                              << textAt(chat, chat.messages()->rowCount() - 1).left(2500);
        }
    }

    void conUnModeloDeVerdad() {
        const QString runtime = qEnvironmentVariable("HEXCORE_RUNTIME"), model = qEnvironmentVariable("HEXCORE_MODEL");
        if (runtime.isEmpty() || model.isEmpty())
            QSKIP("solo con HEXCORE_RUNTIME y HEXCORE_MODEL");
        QTemporaryDir dir;
        const QString root = dir.filePath("adivina");
        QVERIFY(write(root + "/juego.py", "import random\n\nMAXIMO = 10\nINTENTOS = 3\n\ndef jugar():\n    secreto = random.randint(1, MAXIMO)\n"
                                          "    for _ in range(INTENTOS):\n        n = int(input(\"Número: \"))\n        if n == secreto:\n"
                                          "            print(\"¡Acertaste!\")\n            return\n    print(\"Era\", secreto)\n\njugar()\n"));
        QVERIFY(write(root + "/leeme.md", "# Adivina\n\nAdivina un número del 1 al 10 en 3 intentos.\n"));
        ConversationStore store;
        QVERIFY(store.open(":memory:"));
        ChatSession chat;
        chat.setStore(&store);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({"files", "write_files"});   // sin comandos: aquí no hacen falta
        chat.start(runtime, model, {"--ctx", "20000"});
        QTRY_COMPARE_WITH_TIMEOUT(chat.state(), ChatSession::State::Ready, 120000);
        const QString where = QDir::toNativeSeparators(root);
        const QList<QStringList> talks{
            {QStringLiteral("En %1 tengo un juego. Haz que diga si el número es mayor o menor, pon el máximo en 50 y los intentos en 6, "
                            "y que el leeme diga lo mismo. Déjame apuntado para otro día que falta traducirlo al inglés.").arg(where),
             QStringLiteral("cambia los intentos a 7")},
            {QStringLiteral("Seguimos con el juego de %1. ¿Qué quedaba por hacer?").arg(where)}};
        for (const QStringList& talk : talks) {
            chat.newConversation();
            for (const QString& said : talk) {
                chat.send(said);
                (void)QTest::qWaitFor([&] {
                    if (!chat.permission().isEmpty())
                        answerRealModel(chat);
                    return chat.state() == ChatSession::State::Ready;
                }, 280000);
                QStringList used;
                for (const QJsonValue& round : QJsonDocument::fromJson(store.messages(chat.currentConversation()).last().tools.toUtf8()).array())
                    for (const QJsonValue& one : round.isArray() ? round.toArray() : QJsonArray{round})
                        used.append(one["name"].toString() + (one["failed"].toBool() ? " (falla)" : ""));
                qInfo().noquote() << "\n>" << said << "\nusa:" << used.join(", ") << "\n" << textAt(chat, chat.messages()->rowCount() - 1).left(900);
            }
            for (const QString& path : chat.desk()->files())
                qInfo().noquote() << "EN LA MESA" << path << "\n" << textOf(path).left(1200);
        }
    }
};

QTEST_MAIN(ChatSessionAgentDeskTest)
#include "test_chat_session_agentdesk.moc"
