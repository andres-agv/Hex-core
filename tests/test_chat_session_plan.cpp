// Las tareas de muchos pasos en el agente: el plan (`update_plan`), que siga
// solo hasta acabarlo y comprobarlo, y los comandos con carpeta o que se
// quedan en marcha. Con el runtime de mentira y su guion de llamadas.
#include "chat_session_fixture.hpp"
#include "hexcore/command_runner.hpp"
#include "hexcore/watchers.hpp"

#include <QDir>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <csignal>
#endif

namespace {

QJsonObject call(const QString& name, const QJsonObject& arguments) {
    return {{"name", name}, {"arguments", arguments}};
}

QJsonObject step(const QString& text, const QString& status, const QString& result = {}) {
    QJsonObject s{{"step", text}, {"status", status}, {"check", QStringLiteral("código de salida 0")}};
    if (!result.isEmpty())
        s.insert("result", result);
    return s;
}

// Un comando que escribe `text` (distinto cada vez: los idénticos seguidos se cortan).
QJsonObject say(const QString& text) {
#ifdef Q_OS_WIN
    const QString command = QStringLiteral("Write-Output '%1'").arg(text);
#else
    const QString command = QStringLiteral("echo %1").arg(text);
#endif
    return call(QStringLiteral("run_command"), {{"command", command}, {"why", "Prueba."}});
}

QJsonObject plan(const QJsonArray& steps) {
    return call(QStringLiteral("update_plan"), {{"steps", steps}});
}

// Agente con esas herramientas y ese guion (llamadas o textos, una vuelta cada uno).
bool agent(ChatSession& chat, const QStringList& tools, const QJsonArray& script) {
    chat.setMode(QStringLiteral("agent"));
    chat.setAgentTools(tools);
    return startReady(chat, withTools(QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact))));
}

bool ends(ChatSession& chat, int ms = 30000) {
    return QTest::qWaitFor([&] { return chat.state() == ChatSession::State::Ready; }, ms);
}

QVariantMap planCard(ChatSession& chat) {
    for (const QVariant& card : chat.messages()->index(1).data(MessageModel::CardsRole).toList())
        if (card.toMap().value("kind").toString() == QLatin1String("plan"))
            return card.toMap();
    return {};
}

bool alive(qint64 pid) {
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!handle)
        return false;
    DWORD code = 0;
    const bool running = GetExitCodeProcess(handle, &code) && code == STILL_ACTIVE;
    CloseHandle(handle);
    return running;
#else
    return ::kill(pid_t(pid), 0) == 0;
#endif
}

}

class ChatSessionPlanTest : public QObject {
    Q_OBJECT
private slots:
    // Acaba diciendo «ahora sigo» con un paso pendiente: Hex le devuelve el
    // turno con lo que queda, sigue solo, y la lista acaba toda tachada. Lo que
    // dijo al pararse se queda en la respuesta.
    void siguieSoloHastaAcabarElPlan() {
        ChatSession chat;
        const QJsonArray script{
            plan({step("Clonar el proyecto", "done", "existe CMakeLists.txt"), step("Compilar", "pending")}),
            QStringLiteral("Ahora sigo con la compilación."),
            plan({step("Clonar el proyecto", "done", "existe CMakeLists.txt"),
                  step("Compilar", "done", "código 0 y existe build/app.exe")})};
        QVERIFY(agent(chat, {"disk_explore"}, script));
        chat.send(QStringLiteral("baja el proyecto y compílalo"));
        QVERIFY(ends(chat));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.startsWith(QStringLiteral("Ahora sigo con la compilación.")), qPrintable(answer));
        // El recordatorio llegó con el paso que faltaba, una sola vez.
        QVERIFY(answer.contains(QStringLiteral("your plan still has steps that are not done:\n2. Compilar")));
        QCOMPARE(answer.count(QStringLiteral("your plan still has steps")), 1);
        const QVariantList steps = planCard(chat).value("steps").toList();
        QCOMPARE(steps.size(), 2);
        QCOMPARE(steps.at(1).toMap().value("status").toString(), QStringLiteral("done"));
        QCOMPARE(steps.at(1).toMap().value("result").toString(), QStringLiteral("código 0 y existe build/app.exe"));
    }

    // Cada modelo llama a su manera: la lista con otro nombre, un paso como
    // texto suelto o con otra clave, el estado con otras palabras. Vale igual.
    void elPlanSeEntiendeDeOtrasFormas() {
        ChatSession chat;
        const QJsonArray steps{QStringLiteral("Buscar el repositorio"),
                               QJsonObject{{"title", "Compilar"}, {"status", "Completed"}, {"result", "código 0"}},
                               QJsonObject{{"task", "Probar"}, {"status", "In Progress"}}};
        QVERIFY(agent(chat, {"disk_explore"}, {call(QStringLiteral("update_plan"), {{"plan", steps}})}));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat));
        const QVariantList shown = planCard(chat).value("steps").toList();
        QCOMPARE(shown.size(), 3);
        QCOMPARE(shown.at(0).toMap().value("text").toString(), QStringLiteral("Buscar el repositorio"));
        QCOMPARE(shown.at(0).toMap().value("status").toString(), QStringLiteral("pending"));
        QCOMPARE(shown.at(1).toMap().value("status").toString(), QStringLiteral("done"));
        QCOMPARE(shown.at(2).toMap().value("text").toString(), QStringLiteral("Probar"));
        QCOMPARE(shown.at(2).toMap().value("status").toString(), QStringLiteral("in_progress"));
    }

    // Un paso dado por hecho sin decir qué se comprobó no vale: se le devuelve
    // el error y el plan sigue como estaba.
    void hechoSinComprobarNoVale() {
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore"}, {plan({step("Compilar", "done")})}));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("is marked done without result")), qPrintable(textAt(chat, 1)));
        QVERIFY(planCard(chat).isEmpty());
    }

    // Parado por la persona (un paso bloqueado con su porqué): no se le empuja.
    void unPasoBloqueadoNoSeEmpuja() {
        ChatSession chat;
        const QJsonArray script{
            plan({step("Instalar el compilador", "blocked", "hace falta que lo instales tú"), step("Compilar", "pending")}),
            QStringLiteral("Necesito que instales el compilador.")};
        QVERIFY(agent(chat, {"disk_explore"}, script));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat));
        QCOMPARE(textAt(chat, 1), QStringLiteral("Necesito que instales el compilador."));
    }

    // Si la persona dice que no a un permiso, le toca a ella: tampoco se le empuja.
    void sinPermisoNoSeEmpuja() {
        ChatSession chat;
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output 'hola'");
#else
        const QString command = QStringLiteral("echo hola");
#endif
        const QJsonArray script{plan({step("Instalar lo que falta", "in_progress"), step("Compilar", "pending")}),
                                call(QStringLiteral("run_command"), {{"command", command}, {"why", "Prueba."}}),
                                QStringLiteral("¿Prefieres instalarlo de otra forma?")};
        QVERIFY(agent(chat, {"run_command"}, script));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(QTest::qWaitFor([&] { return !chat.permission().isEmpty(); }, 15000));
        chat.answerPermission(false);
        QVERIFY(ends(chat));
        QVERIFY2(textAt(chat, 1).endsWith(QStringLiteral("¿Prefieres instalarlo de otra forma?")), qPrintable(textAt(chat, 1)));
        QVERIFY(!textAt(chat, 1).contains(QStringLiteral("your plan still has steps")));
    }

    // Si se para una y otra vez con pasos pendientes, se le empuja unas pocas
    // veces y luego se le deja contestar: nunca se queda dando vueltas.
    void losRecordatoriosTienenTope() {
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore"}, {plan({step("Compilar", "pending")}), QStringLiteral("Me paro aquí.")}));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat, 60000));
        QVERIFY(chat.error().isEmpty());
        QVERIFY(textAt(chat, 1).startsWith(QStringLiteral("Me paro aquí.")));
    }

    // Un plan de otro mensaje que no se vuelve a tocar no empuja al siguiente:
    // la persona puede haber cambiado de tema.
    void unPlanViejoNoEmpujaOtroMensaje() {
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore"}, {plan({step("Compilar", "pending")}), QStringLiteral("Me paro aquí.")}));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat, 60000));
        chat.restart(QStringLiteral(FAKE_RUNTIME), QStringLiteral("modelo.hnf"),
                     withTools(QStringLiteral("[\"Hace sol.\"]")));
        QVERIFY(ends(chat));
        chat.send(QStringLiteral("¿qué tiempo hace?"));
        QVERIFY(ends(chat));
        QCOMPARE(textAt(chat, 3), QStringLiteral("Hace sol."));
    }

    // Con plan, cuatro llamadas seguidas sin tocarlo: el resultado de la
    // cuarta le recuerda que lo ponga al día. Y cada comando sabe tras qué
    // texto se ejecutó («at»), para pintarlo ahí.
    void sinTocarElPlanSeLeRecuerda() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output 'uno'");
#else
        const QString command = QStringLiteral("echo uno");
#endif
        Q_UNUSED(command);
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"},
                      {plan({step("Probar", "in_progress")}), QJsonArray{QStringLiteral("Primero esto."), say("uno")},
                       say("dos"), say("tres"), say("cuatro"), plan({step("Probar", "done", "salió uno")})}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat, 60000));
        const QString answer = textAt(chat, 1);
        QCOMPARE(answer.count(QStringLiteral("your plan has not been updated for 4 tool calls")), 1);
        const QVariantList commands = chat.messages()->index(1).data(MessageModel::CommandsRole).toList();
        QCOMPARE(commands.size(), 4);
        QCOMPARE(commands.first().toMap().value("at").toInt(), int(QStringLiteral("Primero esto.").size()));
    }

    // Varias llamadas sin plan: a la tercera se le pide uno, una sola vez.
    void sinPlanSeLePideUno() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output 'uno'");
#else
        const QString command = QStringLiteral("echo uno");
#endif
        Q_UNUSED(command);
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"}, {say("uno"), say("dos"), say("tres"), say("cuatro"), say("cinco")}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat, 60000));
        QCOMPARE(textAt(chat, 1).count(QStringLiteral("this task takes several steps")), 1);
    }

    // Una tarea larga en el primer mensaje llena el contexto con lo que
    // devuelven los comandos: no hay turnos viejos que soltar, así que se
    // acorta lo que devolvieron los primeros y sigue hasta acabar.
    void sinSitioSeAcortaLoQueDevolvieron() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output ('x' * 6000)");
#else
        const QString command = QStringLiteral("printf 'x%.0s' $(seq 6000)");
#endif
        QJsonArray script;
        for (int i = 0; i < 6; ++i)
            script.append(call(QStringLiteral("run_command"),
                               {{"command", command + QStringLiteral("; echo %1").arg(i)}, {"why", "Prueba."}}));
        ChatSession chat;
        chat.setAcceptSafe(true);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({QStringLiteral("run_command")});
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "9000", "--chars-per-token", "4", "--tools", "--reply", "hecho", "--calls",
                                  QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact))}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat, 120000));
        QVERIFY2(chat.messages()->index(1).data(MessageModel::NoteRole).toString().isEmpty(),
                 qPrintable(chat.messages()->index(1).data(MessageModel::NoteRole).toString()));
        QCOMPARE(textAt(chat, 1), QStringLiteral("hecho"));
        QVERIFY(chat.compactions() > 0);
        QCOMPARE(chat.messages()->index(1).data(MessageModel::CommandsRole).toList().size(), 6);
    }

    // Tantas llamadas que ni recortadas caben: las primeras dejan de dársele
    // (con una lista de lo que hicieron) y sigue; se guardan todas.
    void sinSitioNiRecortandoSeDejanLasPrimeras() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output ('y' * 300); echo %1");
#else
        const QString command = QStringLiteral("printf 'y%.0s' $(seq 300); echo %1");
#endif
        QJsonArray script;
        for (int i = 0; i < 24; ++i)
            script.append(call(QStringLiteral("run_command"), {{"command", command.arg(i)}, {"why", "Prueba."}}));
        ChatSession chat;
        chat.setAcceptSafe(true);
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({QStringLiteral("run_command")});
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "3500",
                                  "--chars-per-token", "4", "--tools", "--reply", "hecho", "--calls",
                                  QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact))}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat, 180000));
        QVERIFY2(chat.messages()->index(1).data(MessageModel::NoteRole).toString().isEmpty(),
                 qPrintable(chat.messages()->index(1).data(MessageModel::NoteRole).toString()));
        QCOMPARE(textAt(chat, 1), QStringLiteral("hecho"));
        QCOMPARE(chat.messages()->index(1).data(MessageModel::CommandsRole).toList().size(), 24);
        QVERIFY(chat.compactions() > 0);
    }

    // `folder`: el comando corre en esa carpeta; una que no existe no se propone.
    void elComandoCorreEnSuCarpeta() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("proyecto hex")));
        const QString folder = QDir(dir.path()).filePath(QStringLiteral("proyecto hex"));
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("(Get-Location).Path");
#else
        const QString command = QStringLiteral("pwd");
#endif
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"},
                      {call(QStringLiteral("run_command"), {{"command", command}, {"why", "Prueba."}, {"folder", folder}}),
                       call(QStringLiteral("run_command"),
                            {{"command", command}, {"why", "Prueba."}, {"folder", folder + QStringLiteral("-no-existe")}})}));
        chat.send(QStringLiteral("¿dónde estás?"));
        QVERIFY(ends(chat, 60000));
        const QString answer = textAt(chat, 1);
        QVERIFY2(answer.contains(QDir::toNativeSeparators(folder)), qPrintable(answer));
        QVERIFY(answer.contains(QStringLiteral("is not an existing folder")));
        const QVariantList commands = chat.messages()->index(1).data(MessageModel::CommandsRole).toList();
        QCOMPARE(commands.first().toMap().value("folder").toString(), QDir::toNativeSeparators(folder));
    }

    // `background`: lo que no acaba solo se deja en marcha; el modelo recibe lo
    // que lleva escrito, su número de proceso y cómo pararlo. Al irse la
    // sesión (al cerrar Hex) se para.
    void loQueNoAcabaSeQuedaEnMarcha() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output 'arrancado'; Start-Sleep -Seconds 120");
#else
        const QString command = QStringLiteral("echo arrancado; sleep 120");
#endif
        qint64 pid = 0;
        {
            ChatSession chat;
            chat.setAcceptSafe(true);
            QVERIFY(agent(chat, {"run_command"},
                          {call(QStringLiteral("run_command"),
                                {{"command", command}, {"why", "Prueba."}, {"background", true}})}));
            chat.send(QStringLiteral("arráncalo"));
            QVERIFY(ends(chat, 60000));
            const QString answer = textAt(chat, 1);
            const QRegularExpressionMatch found =
                QRegularExpression(QStringLiteral("running in the background \\(process (\\d+)\\)")).match(answer);
            QVERIFY2(found.hasMatch(), qPrintable(answer));
            QVERIFY(answer.contains(QStringLiteral("arrancado")));
            QVERIFY(answer.contains(QStringLiteral("To stop it:")));
            pid = found.captured(1).toLongLong();
            QVERIFY(alive(pid));
            const QVariantList commands = chat.messages()->index(1).data(MessageModel::CommandsRole).toList();
            QCOMPARE(commands.first().toMap().value("ended").toString(), QStringLiteral("background"));
            QVERIFY(!commands.first().toMap().value("failed").toBool());
        }
        QVERIFY(QTest::qWaitFor([&] { return !alive(pid); }, 10000));
    }

    // Lo que no acaba en 30 segundos sigue en marcha y el modelo recupera el
    // turno (antes esperaba hasta 15 minutos a un servidor que no acaba nunca).
    void loQueTardaPasaASegundoPlano() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output 'sirviendo'; Start-Sleep -Seconds 120");
#else
        const QString command = QStringLiteral("echo sirviendo; sleep 120");
#endif
        qint64 pid = 0;
        {
            ChatSession chat;
            chat.setAcceptSafe(true);
            // Lo que se queda en marcha se apunta con los observadores.
            hexcore::Watchers tasks;
            tasks.open({});
            connect(qobject_cast<hexcore::CommandRunner*>(chat.agentTool("run_command")), &hexcore::CommandRunner::leftRunning, &tasks,
                    [&](qint64 left, const QString& what, const QString& why, const QString& folder, const QString& log) {
                hexcore::Watcher w;
                w.pid = left;
                w.name = why;
                w.command = what;
                w.folder = folder;
                w.log = log;
                tasks.adopt(w);
            });
            QVERIFY(agent(chat, {"run_command"}, {call(QStringLiteral("run_command"), {{"command", command}, {"why", "Prueba."}})}));
            chat.send(QStringLiteral("arráncalo"));
            QVERIFY(ends(chat, 90000));
            const QString answer = textAt(chat, 1);
            const QRegularExpressionMatch found = QRegularExpression(
                QStringLiteral("goes on running in the background \\(process (\\d+)\\)")).match(answer);
            QVERIFY2(found.hasMatch(), qPrintable(answer));
            QVERIFY(answer.contains(QStringLiteral("sirviendo")));
            QVERIFY(answer.contains(QStringLiteral("To wait for it:")));
            pid = found.captured(1).toLongLong();
            // En el lateral, con su comando, y de ahí se para.
            QCOMPARE(tasks.all().size(), 1);
            const hexcore::Watcher w = tasks.all().first();
            QCOMPARE(w.pid, pid);
            QCOMPARE(w.command, command);
            QVERIFY(w.active());
            // La salida, sin la línea del propio comando.
            QVERIFY(tasks.output(w.id).startsWith(QStringLiteral("sirviendo")));
            QVERIFY(tasks.stopByPerson(double(w.id)));
            QVERIFY(QTest::qWaitFor([&] { return !alive(pid); }, 10000));
            QTRY_COMPARE(tasks.activeCount(), 0);
        }
        QVERIFY(QTest::qWaitFor([&] { return !alive(pid); }, 10000));
    }

    // Contesta con el informe y deja sin tachar el último paso («contarlo»):
    // se da por hecho, sin otra vuelta.
    void elInformeFinalCierraElPlan() {
        ChatSession chat;
        const QString report = QStringLiteral("Hecho: ") + QString(320, QLatin1Char('x'));
        QVERIFY(agent(chat, {"disk_explore"},
                      {plan({step("Compilar", "done", "código 0"), step("Contar el resultado", "in_progress")}),
                       report}));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat));
        QCOMPARE(textAt(chat, 1), report);
        const QVariantList steps = planCard(chat).value("steps").toList();
        QCOMPARE(steps.last().toMap().value("status").toString(), QStringLiteral("done"));
    }

    // Tras recordárselo vuelve a contestar sin usar nada: no se le insiste.
    void unSoloRecordatorioSiNoHaceNada() {
        ChatSession chat;
        QVERIFY(agent(chat, {"disk_explore"},
                      {plan({step("Compilar", "pending"), step("Probar", "pending")}), QStringLiteral("Me paro."),
                       QStringLiteral("Sigo parado.")}));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat));
        QCOMPARE(textAt(chat, 1), QStringLiteral("Me paro.\n\nSigo parado."));
    }

    // Lo que lanza el modelo no puede abrir ventanas que pidan cuenta: git,
    // ante un repositorio que no existe, abría la de elegir cuenta de GitHub.
    void losComandosNoPidenCuenta() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output \"[$env:GCM_INTERACTIVE/$env:GIT_TERMINAL_PROMPT]\"");
#else
        const QString command = QStringLiteral("echo \"[$GCM_INTERACTIVE/$GIT_TERMINAL_PROMPT]\"");
#endif
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"}, {call(QStringLiteral("run_command"), {{"command", command}, {"why", "Prueba."}})}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat));
        const QVariantList commands = chat.messages()->index(1).data(MessageModel::CommandsRole).toList();
        QCOMPARE(commands.size(), 1);
        QVERIFY(commands.first().toMap().value(QStringLiteral("output")).toString().contains(QStringLiteral("[never/0]")));
    }

    // Un comando que acaba con su propio `exit`: se sabe con qué código. Antes se
    // daba por cortado desde fuera.
    void unExitDelComandoSeSabe() {
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"}, {call(QStringLiteral("run_command"), {{"command", "echo hola; exit 3"}, {"why", "Prueba."}})}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat));
        const QVariantMap run = chat.messages()->index(1).data(MessageModel::CommandsRole).toList().value(0).toMap();
        QCOMPARE(run.value(QStringLiteral("exit")).toInt(), 3);
        QCOMPARE(run.value(QStringLiteral("output")).toString(), QStringLiteral("hola"));
    }

#ifdef Q_OS_WIN
    // Un programa con la ruta entre comillas se ejecuta: PowerShell lo tomaría
    // por una cadena y daría error de sintaxis por lo que va detrás.
    void elProgramaEntreComillasSeEjecuta() {
        const QString cmd = QStandardPaths::findExecutable(QStringLiteral("cmd"));
        QVERIFY(!cmd.isEmpty());
        const QString command = QStringLiteral("\"%1\" /c echo entre-comillas").arg(QDir::toNativeSeparators(cmd));
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"}, {call(QStringLiteral("run_command"), {{"command", command}, {"why", "Prueba."}})}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat));
        const QVariantMap run = chat.messages()->index(1).data(MessageModel::CommandsRole).toList().first().toMap();
        QVERIFY2(run.value(QStringLiteral("output")).toString().contains(QStringLiteral("entre-comillas")),
                 qPrintable(run.value(QStringLiteral("output")).toString()));
    }
#endif

    // En bucle: la misma llamada exacta una y otra vez. A la tercera seguida
    // se le rechaza sin ejecutarla.
    void elMismoComandoEnBucleSeCorta() {
#ifdef Q_OS_WIN
        const QString command = QStringLiteral("Write-Output 'igual'");
#else
        const QString command = QStringLiteral("echo igual");
#endif
        const QJsonObject run = call(QStringLiteral("run_command"), {{"command", command}, {"why", "Prueba."}});
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"}, {run, run, run, run}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat, 60000));
        QCOMPARE(chat.messages()->index(1).data(MessageModel::CommandsRole).toList().size(), 2);
        QCOMPARE(textAt(chat, 1).count(QStringLiteral("gave the same result each time")), 2);
    }

    // También alternando dos llamadas que dan siempre lo mismo (A B A B…).
    void dosComandosAlternandoEnBucleSeCortan() {
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"}, {say("a"), say("b"), say("a"), say("b"), say("a"), say("b")}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat, 60000));
        QCOMPARE(chat.messages()->index(1).data(MessageModel::CommandsRole).toList().size(), 4);
        QCOMPARE(textAt(chat, 1).count(QStringLiteral("gave the same result each time")), 2);
    }

    // Se le va la respuesta en largo (razonando, por ejemplo) con el plan a
    // medias: en vez de acabar con «cortado», se le devuelve el turno.
    void cortadoConElPlanAMediasSigue() {
        ChatSession chat;
        chat.setMode(QStringLiteral("agent"));
        chat.setAgentTools({QStringLiteral("disk_explore")});
        const QJsonArray script{plan({step("Compilar", "pending")})};
        QVERIFY(startReady(chat, {"--bos", "<bos>", "--ctx", "30000", "--tools", "--block", "8", "--reply",
                                  "uno dos tres cuatro cinco seis siete ocho nueve diez once doce", "--calls",
                                  QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact))}));
        chat.send(QStringLiteral("compílalo"));
        QVERIFY(ends(chat, 60000));
        QVERIFY(textAt(chat, 1).count(QStringLiteral("uno dos")) >= 2);
    }

#ifdef Q_OS_WIN
    // Lo que un programa escribe en stderr no es un fallo si acaba con 0 (git
    // clone, java -version lo hacen siempre), y sale como su texto, sin el
    // envoltorio de error de PowerShell. Con otro código, sí falla.
    void loQueVaAStderrNoEsUnFallo() {
        const QJsonObject warns = call(QStringLiteral("run_command"),
                                       {{"command", QStringLiteral("cmd /c \"echo aviso 1>&2\"")}, {"why", "Prueba."}});
        const QJsonObject fails = call(QStringLiteral("run_command"),
                                       {{"command", QStringLiteral("cmd /c \"echo malo 1>&2 & exit /b 3\"")},
                                        {"why", "Prueba."}});
        const QJsonObject missing = call(QStringLiteral("run_command"),
                                         {{"command", QStringLiteral("Get-Item C:\\no-existe-hex")}, {"why", "Prueba."}});
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"}, {warns, fails, missing}));
        chat.send(QStringLiteral("pruébalo"));
        QVERIFY(ends(chat, 60000));
        const QVariantList commands = chat.messages()->index(1).data(MessageModel::CommandsRole).toList();
        QCOMPARE(commands.size(), 3);
        const QVariantMap ok = commands.at(0).toMap();
        QVERIFY2(!ok.value("failed").toBool(), qPrintable(ok.value("output").toString()));
        QCOMPARE(ok.value("output").toString().trimmed(), QStringLiteral("aviso"));
        QVERIFY(commands.at(1).toMap().value("failed").toBool());
        QCOMPARE(commands.at(1).toMap().value("exit").toInt(), 3);
        QVERIFY(commands.at(2).toMap().value("failed").toBool());
    }

    // En PowerShell 5.1 `curl` es Invoke-WebRequest y `curl -s` fallaba
    // siempre: llega al curl.exe de Windows.
    void curlEsElPrograma() {
        ChatSession chat;
        chat.setAcceptSafe(true);
        QVERIFY(agent(chat, {"run_command"},
                      {call(QStringLiteral("run_command"),
                            {{"command", QStringLiteral("curl -s --version")}, {"why", "Prueba."}})}));
        chat.send(QStringLiteral("mira curl"));
        QVERIFY(ends(chat, 60000));
        const QVariantMap command =
            chat.messages()->index(1).data(MessageModel::CommandsRole).toList().first().toMap();
        QVERIFY2(!command.value("failed").toBool(), qPrintable(command.value("output").toString()));
        QVERIFY(command.value("output").toString().startsWith(QStringLiteral("curl ")));
    }
#endif

    // Lo que se deja en marcha no puede ir como administrador.
    void enMarchaYComoAdministradorNo() {
        ChatSession chat;
        QVERIFY(agent(chat, {"run_command"},
                      {call(QStringLiteral("run_command"),
                            {{"command", QStringLiteral("servidor")}, {"why", "Prueba."}, {"background", true},
                             {"admin", true}})}));
        chat.send(QStringLiteral("arráncalo"));
        QVERIFY(ends(chat));
        QVERIFY2(textAt(chat, 1).contains(QStringLiteral("cannot run as administrator")), qPrintable(textAt(chat, 1)));
    }
};

QTEST_MAIN(ChatSessionPlanTest)
#include "test_chat_session_plan.moc"
