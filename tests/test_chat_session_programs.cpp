// Quién tiene abierto lo que no se deja borrar, y cerrarlo con permiso. Con un
// programa de verdad que tiene un fichero abierto, como godot-ai tenía la caché
// de uv (2026-12-12): el modelo se inventó que era «un .venv activo».
#include "chat_session_fixture.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include "hexcore/installed_apps.hpp"
#include "hexcore/program_closer.hpp"
#include "hexcore/program_opener.hpp"
#include "hexcore/running_programs.hpp"

using hexcore::InstalledApp;
using hexcore::ToolCall;
using hexcore::ToolResult;
using hexcore::ProgramOpener;
using hexcore::RunningProgram;

namespace {

QString callsJson(const QString& name, const QJsonObject& arguments) {
    return QString::fromUtf8(QJsonDocument(QJsonArray{QJsonObject{{"name", name}, {"arguments", arguments}}})
                                 .toJson(QJsonDocument::Compact));
}

bool agent(ChatSession& chat, const QStringList& tools, const QString& name, const QJsonObject& arguments) {
    chat.setMode(QStringLiteral("agent"));
    chat.setAgentTools(tools);
    return startReady(chat, withTools(callsJson(name, arguments)));
}

bool asks(ChatSession& chat) {
    chat.send(QStringLiteral("hazlo"));
    return QTest::qWaitFor([&] { return !chat.permission().isEmpty(); }, 15000);
}

bool ends(ChatSession& chat) {
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, 30000);
}

bool write(const QString& path) {
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write("hola") == 4;
}

bool listed(const QList<RunningProgram>& programs, qint64 pid) {
    return std::any_of(programs.cbegin(), programs.cend(), [&](const RunningProgram& p) { return p.pid == pid; });
}

// Un programa aparte que tiene el fichero abierto sin dejar borrarlo.
bool holdOpen(QProcess& child, const QString& path) {
#ifdef Q_OS_WIN
    child.start(QStringLiteral("powershell"),
                {"-NoProfile", "-NonInteractive", "-Command",
                 QStringLiteral("$f=[System.IO.File]::Open('%1','Open','Read','None'); Start-Sleep 120")
                     .arg(QDir::toNativeSeparators(path))});
#else
    child.start(QStringLiteral("sh"), {"-c", "exec 3<\"$0\"; sleep 120", path});
#endif
    return child.waitForStarted(10000) &&
           QTest::qWaitFor([&] { return listed(hexcore::programsUsing({path}), child.processId()); }, 20000);
}

ToolResult openerRun(ProgramOpener& tool, const QString& name, const QJsonObject& arguments) {
    ToolResult got;
    bool done = false;
    const auto link = QObject::connect(&tool, &ProgramOpener::finished, &tool, [&](const ToolResult& result) {
        got = result;
        done = true;
    });
    ToolCall call;
    call.id = QStringLiteral("o1");
    call.name = name;
    call.arguments = arguments;
    tool.run(call, {});
    [&] { QTRY_VERIFY_WITH_TIMEOUT(done, 30000); }();
    QObject::disconnect(link);
    return got;
}

}

class ChatSessionProgramsTest : public QObject {
    Q_OBJECT
private slots:
    // Se sabe quién lo tiene abierto, por el fichero y por su carpeta; se puede
    // cerrar, y entonces se deja borrar.
    void quienLoTieneAbiertoYCerrarlo() {
        QTemporaryDir dir;
        const QString file = dir.filePath("archivo.pyd");
        QVERIFY(write(file));
        QProcess child;
        QVERIFY(holdOpen(child, file));
        QVERIFY(listed(hexcore::programsUsing({dir.path()}), child.processId()));
        RunningProgram program;
        QVERIFY(hexcore::runningProgram(child.processId(), &program));
        QVERIFY(!program.name.isEmpty());
        QVERIFY(program.started != 0);
        QCOMPARE(hexcore::closeRefusal(program), QString());
        QVERIFY(hexcore::programList({program}).endsWith(QStringLiteral("(pid %1)").arg(child.processId())));
        QString why;
        QVERIFY2(hexcore::closeProgram(program, &why), qPrintable(why));
        QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::remove(file) || !QFile::exists(file), 10000);
    }

    // El número de un proceso se reutiliza: si con ese número hay ahora otro
    // programa, u otro arranque del mismo, ya no es el que se preguntó.
    void elMismoNumeroPuedeSerOtroPrograma() {
        const RunningProgram seen{4242, "editor.exe", "C:/apps/editor.exe", 1000};
        QVERIFY(hexcore::sameProgram(seen, seen));
        QVERIFY(hexcore::sameProgram(seen, {4242, "EDITOR.EXE", "C:/apps/editor.exe", 1000}));
        QVERIFY(!hexcore::sameProgram(seen, {4242, "otro.exe", "C:/apps/otro.exe", 1000}));
        QVERIFY(!hexcore::sameProgram(seen, {4242, "editor.exe", "D:/copia/editor.exe", 1000}));
        // El mismo programa abierto otra vez, con el número del que se cerró.
        QVERIFY(!hexcore::sameProgram(seen, {4242, "editor.exe", "C:/apps/editor.exe", 2000}));
        // Si el arranque no se deja saber, valen el nombre y la ruta.
        QVERIFY(hexcore::sameProgram(seen, {4242, "editor.exe", "C:/apps/editor.exe", 0}));
    }

    // Y al cerrar se comprueba sobre el proceso mismo: uno que no arrancó
    // cuando el que se vio no se toca.
    void noCierraOtroArranqueConElMismoNumero() {
        QTemporaryDir dir;
        const QString file = dir.filePath("archivo.pyd");
        QVERIFY(write(file));
        QProcess child;
        QVERIFY(holdOpen(child, file));
        RunningProgram program;
        QVERIFY(hexcore::runningProgram(child.processId(), &program));
        RunningProgram stale = program;
        stale.started = program.started - 12345;
        QString why;
        QVERIFY(!hexcore::closeProgram(stale, &why));
        QVERIFY2(why.contains(QStringLiteral("now belongs to another program")), qPrintable(why));
        QCOMPARE(child.state(), QProcess::Running);
        child.kill();
        child.waitForFinished();
    }

    // Hex mismo, su motor y lo del sistema no se cierran.
    void loQueNoSeCierra() {
        RunningProgram self;
        QVERIFY(hexcore::runningProgram(QCoreApplication::applicationPid(), &self));
        QCOMPARE(hexcore::closeRefusal(self), QStringLiteral("it is Hex itself"));
        QCOMPARE(hexcore::closeRefusal({123456, "helios_runtime.exe", {}}), QStringLiteral("it is the model engine Hex is using"));
#ifdef Q_OS_WIN
        QCOMPARE(hexcore::closeRefusal({123456, "svchost.exe", {}}), QStringLiteral("it is part of the operating system"));
#else
        QCOMPARE(hexcore::closeRefusal({123456, "systemd", {}}), QStringLiteral("it is part of the operating system"));
#endif
    }

    // Borrar del todo lo que otro programa tiene abierto: el modelo lee quién es.
    // (En Linux un fichero abierto se deja borrar.)
    void alNoPoderBorrarDiceQuienLoUsa() {
#ifndef Q_OS_WIN
        QSKIP("En Linux un fichero abierto se borra igual.");
#endif
        QTemporaryDir dir;
        const QString file = dir.filePath("archivo.pyd");
        QVERIFY(write(file));
        QProcess child;
        QVERIFY(holdOpen(child, file));
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "delete"}, "delete_permanently",
                      {{"paths", QJsonArray{QDir::toNativeSeparators(file)}}}));
        QVERIFY(asks(chat));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        const QString prompt = textAt(chat, 1);
        QVERIFY2(prompt.contains(QStringLiteral("it could not be deleted. It is in use by these programs: ")) &&
                     prompt.contains(QStringLiteral("(pid %1)").arg(child.processId())),
                 qPrintable(prompt));
        QVERIFY(!prompt.contains(QStringLiteral("things in it")));
        child.kill();
        child.waitForFinished();
    }

    // Cerrar los programas de una ruta: se pregunta enseñando cuáles y, con el
    // sí, se cierran.
    void cierraLosProgramasConPermiso() {
        QTemporaryDir dir;
        const QString file = dir.filePath("archivo.pyd");
        QVERIFY(write(file));
        QProcess child;
        QVERIFY(holdOpen(child, file));
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "open_programs", "close_programs"}, "close_programs",
                      {{"path", QDir::toNativeSeparators(dir.path())}}));
        QVERIFY(asks(chat));
        const QVariantMap asked = chat.permission();
        QVERIFY(asked.value("title").toString().startsWith(QStringLiteral("Close th")));
        QVERIFY(asked.value("permanent").toBool());
        const QVariantList items = asked.value("items").toList();
        QVERIFY(std::any_of(items.cbegin(), items.cend(), [&](const QVariant& item) {
            return item.toMap().value("size").toString() == QStringLiteral("process %1").arg(child.processId());
        }));
        QCOMPARE(child.state(), QProcess::Running);
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 10000);
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("(tool_response)Closed (")), qPrintable(textAt(chat, 1)));
    }

    // Por su nombre, como lo dice la persona («cierra el RustDesk»): se busca por
    // el ejecutable, sin espacios ni mayúsculas, y se pregunta igual. Con una
    // copia de un programa del sistema con un nombre que no tiene nadie más.
    void cierraUnProgramaPorSuNombre() {
        QTemporaryDir dir;
#ifdef Q_OS_WIN
        const QString exe = dir.filePath("HexPrueba.exe");
        QVERIFY(QFile::copy(QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/PING.EXE"), exe));
        const QStringList arguments{"-n", "120", "127.0.0.1"};
#else
        const QString exe = dir.filePath("HexPrueba");
        QVERIFY(QFile::copy(QStringLiteral("/bin/sleep"), exe));
        QFile(exe).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QStringList arguments{"120"};
#endif
        QProcess child;
        child.start(exe, arguments);
        QVERIFY(child.waitForStarted(10000));
        const auto running = hexcore::runningPrograms();
        QVERIFY(listed(running, child.processId()));

        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "open_programs", "close_programs"}, "close_programs", {{"name", "hex prueba"}}));
        QVERIFY(asks(chat));
        const QVariantList items = chat.permission().value("items").toList();
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.first().toMap().value("size").toString(), QStringLiteral("process %1").arg(child.processId()));
        chat.answerPermission(true);
        QVERIFY(ends(chat));
        QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 10000);
        const QString said = textAt(chat, 1);
        QVERIFY2(said.contains(QStringLiteral("(tool_response)Closed (1)")), qPrintable(said));
        QVERIFY2(!said.contains(QStringLiteral("Now try again")), qPrintable(said));

        // Lo que no está en marcha se dice, sin preguntar nada.
        ChatSession none;
        QVERIFY(agent(none, {"disk_explore", "open_programs", "close_programs"}, "close_programs", {{"name", "programa que no existe"}}));
        QSignalSpy asked(&none, &ChatSession::permissionChanged);
        none.send(QStringLiteral("cierra"));
        QVERIFY(ends(none));
        QCOMPARE(asked.count(), 0);
        QVERIFY2(textAt(none, 1).contains(QStringLiteral("No running program is called")), qPrintable(textAt(none, 1)));
    }

    // Por número: Hex mismo no se ofrece, y entonces no hay nada que preguntar.
    void aHexNoLoCierra() {
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "open_programs", "close_programs"}, "close_programs",
                      {{"pids", QJsonArray{QCoreApplication::applicationPid()}}}));
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        chat.send(QStringLiteral("cierra"));
        QVERIFY(ends(chat));
        QCOMPARE(asked.count(), 0);
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("it is Hex itself, so it is not closed")), qPrintable(textAt(chat, 1)));
    }
    // Abre por el nombre del menú, sin tildes ni mayúsculas; si vale para
    // varios no abre ninguno; lo que no es un programa, y Hex, no se ofrecen.
    void abreProgramasPorSuNombre() {
        ProgramOpener tool;
        tool.setLister([] {
            return QList<InstalledApp>{{"Calculadora", "Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"},
                                       {"Word", "C:\\Program Files\\Microsoft Office\\WINWORD.EXE"},
                                       {"WordPad", "Microsoft.Windows.WordPad"},
                                       {"Steam", "C:\\Games\\Steam\\steam.exe"},
                                       {"Steam VR", "Valve.SteamVR"},
                                       {"Desinstalar Steam", "C:\\Games\\Steam\\uninstall.exe"},
                                       {"Léame", "C:\\Games\\Steam\\readme.txt"},
                                       {"Manual", "C:\\Games\\Steam\\manual.pdf"},
                                       {"Hex", "C:\\Program Files\\Hex\\hex-core.exe"},
                                       {"Steam web", "https://store.steampowered.com"},
                                       {"Fallout 76", "steam://rungameid/1151340"}};
        });
        QStringList opened;
        bool works = true;
        tool.setLauncher([&](const InstalledApp& app, QString* why) {
            if (!works) {
                *why = QStringLiteral("no way");
                return false;
            }
            opened.append(app.name);
            return true;
        });

        ToolResult result = openerRun(tool, "open_program", {{"name", "calculadora"}});
        QVERIFY(!result.failed);
        QCOMPARE(opened, (QStringList{"Calculadora"}));
        QVERIFY2(result.text.startsWith(QStringLiteral("Calculadora is opening")), qPrintable(result.text));
        // Igual gana a parecido; lo que trae palabras de más, al que las tiene todas.
        openerRun(tool, "open_program", {{"name", "Word"}});
        openerRun(tool, "open_program", {{"name", "Microsoft Word"}});
        openerRun(tool, "open_program", {{"name", "STEAM"}});
        // Un juego del menú, que es un enlace de su lanzador.
        openerRun(tool, "open_program", {{"name", "fallout"}});
        QCOMPARE(opened, (QStringList{"Calculadora", "Word", "Word", "Steam", "Fallout 76"}));

        result = openerRun(tool, "open_program", {{"name", "ste"}});
        QVERIFY(!result.failed);
        QCOMPARE(opened.size(), 5);
        QVERIFY2(result.text.startsWith(QStringLiteral("Several installed programs match «ste»")), qPrintable(result.text));
        QVERIFY(result.text.contains(QStringLiteral("\nSteam\nSteam VR\n")));

        for (const char* name : {"hex", "Léame", "Manual", "web store"}) {
            result = openerRun(tool, "open_program", {{"name", QString::fromUtf8(name)}});
            QVERIFY2(result.failed && result.text.startsWith(QStringLiteral("No installed program")), name);
        }
        QCOMPARE(opened.size(), 5);
        QVERIFY(openerRun(tool, "open_program", {}).failed);

        works = false;
        result = openerRun(tool, "open_program", {{"name", "wordpad"}});
        QVERIFY(result.failed);
        QCOMPARE(result.text, QStringLiteral("WordPad could not be opened: no way."));

        result = openerRun(tool, "list_programs", {});
        QVERIFY(!result.failed);
        QCOMPARE(result.text, QStringLiteral("Installed programs (6):\nCalculadora\nFallout 76\nSteam\nSteam VR\nWord\nWordPad"));
        result = openerRun(tool, "list_programs", {{"name", "word"}});
        QCOMPARE(result.text, QStringLiteral("Installed programs called like «word» (2):\nWord\nWordPad"));
        result = openerRun(tool, "list_programs", {{"name", "photoshop"}});
        QVERIFY(!result.failed && result.text.startsWith(QStringLiteral("No installed program")));
    }

    // Lo de Linux: el nombre en el idioma de la persona y la orden sin los
    // códigos de campo; lo oculto o para una terminal no se ofrece.
    void leeLosDesktopDeLinux() {
        QTemporaryDir dir;
        const auto entry = [&](const QString& name, const QByteArray& text) {
            const QString path = dir.filePath(name);
            QFile out(path);
            return out.open(QIODevice::WriteOnly) && out.write(text) == text.size() ? path : QString();
        };
        const QString editor = entry("editor.desktop",
            "# un editor\n[Desktop Entry]\nType=Application\nName=Text Editor\nName[es]=Editor de texto\n"
            "Exec=\"/opt/my editor/bin\" --new-window %U\nIcon=editor\n"
            "[Desktop Action new]\nName=New Window\nExec=other\n");
        InstalledApp app;
        QStringList command;
        QVERIFY(hexcore::desktopEntry(editor, QStringLiteral("es_ES"), &app, &command));
        QCOMPARE(app, (InstalledApp{"Editor de texto", editor}));
        QCOMPARE(command, (QStringList{"/opt/my editor/bin", "--new-window"}));
        QVERIFY(hexcore::desktopEntry(editor, QStringLiteral("de_DE"), &app, &command));
        QCOMPARE(app.name, QStringLiteral("Text Editor"));

        const QString escaped = entry("escaped.desktop",
            "[Desktop Entry]\nType=Application\nName=Game\nExec=game\\s--level 100%% %f\n");
        QVERIFY(hexcore::desktopEntry(escaped, QString(), &app, &command));
        QCOMPARE(command, (QStringList{"game", "--level", "100%"}));

        for (const QByteArray& extra : {QByteArray("NoDisplay=true\n"), QByteArray("Hidden=true\n"),
                                        QByteArray("Terminal=true\n")}) {
            const QString hidden = entry("hidden.desktop",
                "[Desktop Entry]\nType=Application\nName=Hidden\nExec=hidden\n" + extra);
            QVERIFY2(!hexcore::desktopEntry(hidden, QString(), &app, &command), extra.constData());
        }
        QVERIFY(!hexcore::desktopEntry(entry("link.desktop", "[Desktop Entry]\nType=Link\nName=Web\nURL=x\n"),
                                       QString(), &app, &command));
        QVERIFY(!hexcore::desktopEntry(dir.filePath("missing.desktop"), QString(), &app, &command));
    }

    // Los de verdad de este equipo, sin abrir ninguno.
    void losProgramasDeEsteEquipo() {
#if defined(Q_OS_WIN)
        const QList<InstalledApp> apps = hexcore::installedApps();
        QVERIFY(!apps.isEmpty());
        QVERIFY(std::all_of(apps.cbegin(), apps.cend(),
                            [](const InstalledApp& app) { return !app.name.isEmpty() && !app.id.isEmpty(); }));
#else
        QSKIP("el menú de verdad solo se mira en Windows");
#endif
    }
};

QTEST_MAIN(ChatSessionProgramsTest)
#include "test_chat_session_programs.moc"
