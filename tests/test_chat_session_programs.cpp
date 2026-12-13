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

#include "hexcore/program_closer.hpp"
#include "hexcore/running_programs.hpp"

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
        QVERIFY(agent(chat, {"disk_explore", "close_programs"}, "close_programs",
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

    // Por número: Hex mismo no se ofrece, y entonces no hay nada que preguntar.
    void aHexNoLoCierra() {
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore", "close_programs"}, "close_programs",
                      {{"pids", QJsonArray{QCoreApplication::applicationPid()}}}));
        QSignalSpy asked(&chat, &ChatSession::permissionChanged);
        chat.send(QStringLiteral("cierra"));
        QVERIFY(ends(chat));
        QCOMPARE(asked.count(), 0);
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("it is Hex itself, so it is not closed")), qPrintable(textAt(chat, 1)));
    }
};

QTEST_MAIN(ChatSessionProgramsTest)
#include "test_chat_session_programs.moc"
