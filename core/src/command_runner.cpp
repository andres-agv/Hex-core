#include "hexcore/command_runner.hpp"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>

#include <atomic>
#include <memory>

#include "disk_walk.hpp"
#include "hexcore/own_folders.hpp"
#include "hexcore/program_downloader.hpp"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

namespace hexcore {

using detail::native;

namespace {

// Lo más largo que se propone de una vez: más, y la persona ya no lo lee.
const int kMaxCommand = 4000;
// Lo que puede tardar como mucho (una instalación grande).
const qint64 kLimitMs = 15 * 60 * 1000;
// Cuánto del final de la salida lee el modelo.
const int kTailChars = 6000;

QRegularExpression pattern(const char* text) {
    return QRegularExpression(QString::fromUtf8(text), QRegularExpression::CaseInsensitiveOption);
}

// Lo que una vez escrito en la salida se queda en el fichero, poco a poco.
class Log {
public:
    explicit Log(const QString& path) : m_file(path) {}
    bool open() { return m_file.open(QIODevice::WriteOnly | QIODevice::Append); }
    void write(const QByteArray& bytes) {
        if (bytes.isEmpty())
            return;
        m_file.write(bytes);
        m_file.flush();
    }
    void close() { m_file.close(); }

private:
    QFile m_file;
};

struct Outcome {
    bool started = false;
    // La persona dijo que no a la ventana del sistema que pide permiso.
    bool refusedByPerson = false;
    bool stopped = false;
    bool timedOut = false;
    int exitCode = -1;
    QString error;
};

#ifdef Q_OS_WIN
// Lo que corre PowerShell. El comando va como texto y se lee ya dentro del
// script, así que un comando mal escrito también da su error como texto y no
// tumba el script entero. Todo lo que escribe (también los errores) sale por la
// salida normal, porque si no PowerShell manda los errores en su formato CLIXML.
// Un error de PowerShell (no solo un programa que acaba mal) cuenta como fallo.
// `sink`: adónde va cada línea; vacío, a la salida del proceso.
QString powershellScript(const QString& command, const QString& sink = {}) {
    QString literal = command;
    literal.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QStringLiteral("[Console]::OutputEncoding = [Text.Encoding]::UTF8\n"
                          "$ProgressPreference = 'SilentlyContinue'\n"
                          "$hexErrors = $Error.Count\n"
                          "$hexFailed = $false\n"
                          "& {\n"
                          "  try { & ([ScriptBlock]::Create('%1')) }\n"
                          "  catch { $_; $script:hexFailed = $true }\n"
                          "} *>&1 | Out-String -Stream -Width 200%2\n"
                          "if ($LASTEXITCODE) { exit $LASTEXITCODE }\n"
                          "if ($hexFailed -or $Error.Count -gt $hexErrors) { exit 1 }\n")
        .arg(literal, sink);
}
QString encoded(const QString& script) {
    const QByteArray utf16(reinterpret_cast<const char*>(script.utf16()), script.size() * 2);
    return QString::fromLatin1(utf16.toBase64());
}
#endif

// Sin elevar: el proceso es nuestro y su salida se lee aquí.
Outcome runPlain(const QString& command, Log& log, const std::shared_ptr<std::atomic_bool>& stop, const QString& program = {},
                 const QStringList& prefix = {}) {
    Outcome out;
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
    Q_UNUSED(prefix);
    // Sin ventana de consola: la salida se ve en el panel.
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
    process.setProgram(program.isEmpty() ? QStringLiteral("powershell.exe") : program);
    process.setArguments({QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-OutputFormat"), QStringLiteral("Text"),
                          QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                          QStringLiteral("-EncodedCommand"), encoded(powershellScript(command))});
#else
    process.setProgram(program.isEmpty() ? QStringLiteral("/bin/sh") : program);
    process.setArguments(prefix + QStringList{QStringLiteral("-c"), command});
#endif
    process.start();
    if (!process.waitForStarted(15000)) {
        out.error = process.errorString();
        return out;
    }
    out.started = true;
    // Nada que contestar: lo que pregunta algo acaba en vez de quedarse esperando.
    process.closeWriteChannel();
    QElapsedTimer clock;
    clock.start();
    while (!process.waitForFinished(200)) {
        log.write(process.readAll());
        if (process.state() == QProcess::NotRunning)
            break;
        if ((stop && *stop) || clock.elapsed() > kLimitMs) {
            (stop && *stop) ? out.stopped = true : out.timedOut = true;
            process.kill();
            process.waitForFinished(5000);
            break;
        }
    }
    log.write(process.readAll());
    out.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    return out;
}

#ifdef Q_OS_WIN
// Elevado: lo lanza Windows tras su ventana de permiso, y como el proceso no
// es nuestro, él mismo va dejando la salida en el fichero.
Outcome runElevated(const QString& command, const QString& logPath, const std::shared_ptr<std::atomic_bool>& stop) {
    Outcome out;
    QString quoted = QDir::toNativeSeparators(logPath);
    quoted.replace(QLatin1Char('\''), QStringLiteral("''"));
    const QString script = powershellScript(
        command, QStringLiteral(" | ForEach-Object { Add-Content -LiteralPath '%1' -Value $_ -Encoding UTF8 }").arg(quoted));
    const std::wstring parameters =
        (QStringLiteral("-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -EncodedCommand ") +
         encoded(script))
            .toStdWString();
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = L"powershell.exe";
    info.lpParameters = parameters.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) {
        const DWORD code = GetLastError();
        if (code == ERROR_CANCELLED)
            out.refusedByPerson = true;
        else
            out.error = QStringLiteral("Windows could not start it (error %1)").arg(code);
        return out;
    }
    out.started = true;
    QElapsedTimer clock;
    clock.start();
    while (WaitForSingleObject(info.hProcess, 200) == WAIT_TIMEOUT) {
        if ((stop && *stop) || clock.elapsed() > kLimitMs) {
            (stop && *stop) ? out.stopped = true : out.timedOut = true;
            TerminateProcess(info.hProcess, 1);
            WaitForSingleObject(info.hProcess, 5000);
            break;
        }
    }
    DWORD code = DWORD(-1);
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    out.exitCode = int(code);
    return out;
}
#endif

QString tail(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const qint64 size = file.size();
    const qint64 from = qMax<qint64>(0, size - kTailChars * 2);
    file.seek(from);
    QString text = QString::fromUtf8(file.readAll());
    text.remove(QChar(0xFEFF));
    if (text.size() > kTailChars)
        text = text.right(kTailChars);
    return (from > 0 ? QStringLiteral("…") : QString()) + text.trimmed();
}

}

CommandRunner::CommandRunner(QObject* parent) : ConfirmedTool(parent) {
    m_logFolder = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/hex-commands");
}

ToolInfo CommandRunner::info() const {
    return {QStringLiteral("run_command"), tr("Commands"),
            tr("Proposes system commands and shows you each one exactly as it would run, with a ▶ button: nothing "
               "runs until you press it. If it needs administrator rights, the system asks you itself; Hex never "
               "sees passwords."),
            true, QString(), QStringLiteral("terminal")};
}

QJsonArray CommandRunner::declarations() const {
#ifdef Q_OS_WIN
    const QString shell = QStringLiteral("Windows PowerShell 5.1");
#else
    const QString shell = QStringLiteral("sh (Linux)");
#endif
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{
             {QStringLiteral("name"), QStringLiteral("run_command")},
             {QStringLiteral("description"),
              QStringLiteral("Runs one command in %1 on this computer and returns its exit code and the end of "
                             "its output. The person sees the exact command first and runs it with a button, so "
                             "call it directly, without asking them yourself first.")
                  .arg(shell)},
             {QStringLiteral("parameters"),
              QJsonObject{
                  {QStringLiteral("type"), QStringLiteral("object")},
                  {QStringLiteral("properties"),
                   QJsonObject{
                       {QStringLiteral("command"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                    {QStringLiteral("description"),
                                     QStringLiteral("The command, exactly as it must run. It cannot ask anything "
                                                    "while it runs.")}}},
                       {QStringLiteral("why"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                    {QStringLiteral("description"),
                                     QStringLiteral("One short sentence, in the person's language, saying what the "
                                                    "command does.")}}},
                       {QStringLiteral("admin"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                                    {QStringLiteral("description"),
                                     QStringLiteral("true only if it needs administrator rights; the system then "
                                                    "asks the person itself.")}}}}},
                  {QStringLiteral("required"), QJsonArray{QStringLiteral("command"), QStringLiteral("why")}}}}}}}};
}

QString CommandRunner::instructions() const {
#ifdef Q_OS_WIN
    const QString shell = QStringLiteral("Windows PowerShell 5.1 syntax (Get-ChildItem, not ls -la)");
    const QString elevate = QStringLiteral("never Start-Process -Verb RunAs or runas");
#else
    const QString shell = QStringLiteral("sh syntax");
    const QString elevate = QStringLiteral("never sudo, su or pkexec");
#endif
    return QStringLiteral(
               "You can run system commands with run_command, in %1. Use it when the person asks for something "
               "only a command can do, or to look something up that your other tools cannot. Each call is one "
               "command; the person sees it exactly and runs it with a button, so keep it short and readable. It "
               "cannot ask anything while it runs: use options that do not ask (-y, --yes, -Force, "
               "--accept-package-agreements). If it needs administrator rights, set admin to true (%2): the system "
               "asks the person, and you never handle passwords. Never use it to remove Hex's own folders or to "
               "get around a tool that refused something. Read the result before going on: say what happened, "
               "and if it failed, why.\n")
        .arg(shell, elevate);
}

ToolActivity CommandRunner::writing() const {
    return {tr("Writing the command…"), QStringLiteral("disk")};
}

ToolActivity CommandRunner::running(const ToolCall&) const {
    return {tr("Running the command…"), QStringLiteral("disk")};
}

ToolActivity CommandRunner::afterwards() const {
    return {tr("Writing the answer…"), QString()};
}

QString CommandRunner::unavailable() const {
    return QStringLiteral("Error: commands cannot be run in this conversation: the person has not turned that on.");
}

QString CommandRunner::declined() const {
    return QStringLiteral("The person chose not to run that command: nothing ran. Do not propose it again unless "
                          "they ask; ask what they prefer instead.");
}

QString CommandRunner::refusal(const QString& given) {
    const QString command = given.trimmed();
    if (command.isEmpty())
        return QStringLiteral("Error: command is empty. Put the whole command in command.");
    if (command.size() > kMaxCommand)
        return QStringLiteral("Error: the command has %L1 characters and the limit is %L2: split it in shorter "
                              "steps, one call each.")
            .arg(command.size())
            .arg(kMaxCommand);
    static const QRegularExpression selfElevation =
        pattern(R"((^|[\s;&|(])(sudo|su|pkexec|doas|runas)(\s|$)|-Verb\s+['"]?RunAs)");
    if (selfElevation.match(command).hasMatch())
        return QStringLiteral("Error: the command elevates itself, and that cannot be answered from here. Remove "
                              "that part and set admin to true instead: the system will ask the person.");
    return {};
}

QString CommandRunner::danger(const QString& command) {
    QStringList why;
    static const QRegularExpression destroys = pattern(
        R"(\brm\s+-[a-z]*[rf]|\bRemove-Item\b|\b(del|erase)\s|\b(rd|rmdir)\s+/s|\bformat(-volume)?\s|\bmkfs|\bdd\s+if=|)"
        R"(>\s*/dev/sd|\bdiskpart\b|\bClear-Disk\b|\bRemove-Partition\b|\bInitialize-Disk\b|\bbcdedit\b|)"
        R"(\breg(\.exe)?\s+delete\b|\bRemove-ItemProperty\b|\bvssadmin\s+delete|\bcipher\s+/w|\btakeown\b|)"
        R"(\bicacls\b|\bch(mod|own)\s+-R\b|\bwipefs\b|\bshred\b|\bUninstall-|\bwinget\s+uninstall|)"
        R"(\b(apt|apt-get|dnf|pacman|zypper)\s+(remove|purge|-R))");
    if (destroys.match(command).hasMatch())
        why.append(tr("It can delete or change a lot, and that cannot be undone."));
    static const QRegularExpression power =
        pattern(R"(\b(shutdown|reboot|poweroff|halt|Stop-Computer|Restart-Computer)\b)");
    if (power.match(command).hasMatch())
        why.append(tr("It can shut down or restart the computer."));
    static const QRegularExpression downloaded = pattern(
        R"(\b(iex|Invoke-Expression)\b|(curl|wget|iwr|irm|Invoke-WebRequest|Invoke-RestMethod)\b.*\|\s*(sh|bash|iex|python))");
    if (downloaded.match(command).hasMatch())
        why.append(tr("It runs code downloaded from the Internet without showing it first."));
    static const QRegularExpression policy = pattern(R"(\bSet-ExecutionPolicy\b|\bSet-MpPreference\b|\bnetsh\b|\bufw\b|\biptables\b)");
    if (policy.match(command).hasMatch())
        why.append(tr("It changes how the computer protects itself."));
    const QString flat = QDir::fromNativeSeparators(command);
    for (const QString& folder : ownFolders())
        if (flat.contains(folder, Qt::CaseInsensitive) || flat.contains(QStringLiteral("Hex-core"), Qt::CaseInsensitive)) {
            why.append(tr("It touches Hex's own files."));
            break;
        }
    // Lo que se acaba de bajar de la web (`download_file`): ejecutarlo nunca
    // va solo, ni con «Aceptar lo seguro».
    for (const QString& file : downloadedFiles())
        if (command.contains(QFileInfo(file).fileName(), Qt::CaseInsensitive)) {
            why.append(tr("It opens a file downloaded from the Internet: run it only if you trust where it comes from."));
            break;
        }
    return why.join(QLatin1Char(' '));
}

bool CommandRunner::prepare(const ToolCall& call, const Work&, ToolPermission* ask, QString* error) {
    const QString command = call.arguments.value(QLatin1String("command")).toString().trimmed();
    const QString why = refusal(command);
    if (!why.isEmpty()) {
        *error = why;
        return false;
    }
    m_command = command;
    m_admin = call.arguments.value(QLatin1String("admin")).toBool();
#ifndef Q_OS_WIN
    if (m_admin && QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty()) {
        *error = QStringLiteral("Error: this computer has no pkexec, so nothing can run as administrator from "
                                "here. Tell the person the command so they can run it in a terminal themselves.");
        return false;
    }
#endif
    ask->command = command;
    ask->danger = danger(command);
    ask->elevated = m_admin;
    ask->safe = ask->danger.isEmpty() && !m_admin;
    ask->title = m_admin ? tr("Run this command as administrator?") : tr("Run this command?");
    QString text = call.arguments.value(QLatin1String("why")).toString().trimmed();
    if (m_admin) {
#ifdef Q_OS_WIN
        const QString note = tr("Windows will ask you for permission on this computer.");
#else
        const QString note = tr("The system will ask for your password on this computer; Hex never sees it.");
#endif
        text = text.isEmpty() ? note : text + QLatin1Char('\n') + note;
    }
    ask->text = text;
    ask->accept = tr("▶ Run");
    ask->decline = tr("Do not run it");
    return true;
}

QString CommandRunner::perform(const ToolCall&, const Work& work, bool* failed) {
    QDir().mkpath(m_logFolder);
    m_log = QDir(m_logFolder).filePath(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) +
                                       QStringLiteral(".log"));
    Log log(m_log);
    if (!log.open()) {
        *failed = true;
        return QStringLiteral("Error: nothing ran: the output file %1 could not be created.").arg(native(m_log));
    }
    log.write((QStringLiteral("> ") + m_command + QStringLiteral("\n\n")).toUtf8());
    log.close();
    m_output.clear();
    m_exitCode = -1;
    m_ended.clear();
    Outcome out;
#ifdef Q_OS_WIN
    if (m_admin) {
        out = runElevated(m_command, m_log, work.stop);
    } else {
        log.open();
        out = runPlain(m_command, log, work.stop);
        log.close();
    }
#else
    log.open();
    out = m_admin ? runPlain(m_command, log, work.stop, QStringLiteral("pkexec"), {QStringLiteral("/bin/sh")})
                  : runPlain(m_command, log, work.stop);
    log.close();
    // pkexec: 126, la persona cerró la ventana; 127, no tiene permiso.
    if (m_admin && (out.exitCode == 126 || out.exitCode == 127) && QFileInfo(m_log).size() < 4096)
        out.refusedByPerson = true;
#endif
    if (out.refusedByPerson) {
        m_ended = QStringLiteral("refused");
        *failed = true;
        return QStringLiteral("The person did not give administrator permission in the system's window: nothing "
                              "ran.");
    }
    if (!out.started) {
        m_ended = QStringLiteral("error");
        *failed = true;
        return QStringLiteral("Error: the command could not start: %1.").arg(out.error);
    }
    QString text;
    if (out.stopped)
        text = QStringLiteral("The person stopped it before it finished.");
    else if (out.timedOut)
        text = QStringLiteral("It was stopped after %1 minutes without finishing.").arg(kLimitMs / 60000);
    else
        text = QStringLiteral("It finished with exit code %1%2.")
                   .arg(out.exitCode)
                   .arg(out.exitCode == 0 ? QStringLiteral(" (success)") : QStringLiteral(" (it failed)"));
    *failed = out.stopped || out.timedOut || out.exitCode != 0;
    m_exitCode = out.exitCode;
    m_ended = out.stopped ? QStringLiteral("stopped") : out.timedOut ? QStringLiteral("timeout") : QString();
    QString output = tail(m_log);
    // Sin la línea del comando, que ya conoce.
    const qsizetype start = output.indexOf(QLatin1Char('\n'));
    output = output.startsWith(QLatin1String("> ")) ? (start < 0 ? QString() : output.mid(start + 1).trimmed()) : output;
    m_output = output;
    text += output.isEmpty() ? QStringLiteral(" It wrote nothing.")
                             : QStringLiteral(" Its output (the end, if long):\n```\n%1\n```").arg(output);
    text += QStringLiteral("\nThe person sees the command and its output in the chat.");
    return text;
}

// Su ficha en el chat: el comando, lo que escribió (el final, si es largo) y
// cómo acabó. Se guarda con la conversación y se despliega al pulsarla.
void CommandRunner::performed(const ToolCall&, ToolResult* result) {
    QJsonObject command{{QStringLiteral("command"), m_command},
                        {QStringLiteral("output"), m_output},
                        {QStringLiteral("exit"), m_exitCode},
                        {QStringLiteral("failed"), result->failed}};
    if (m_admin)
        command.insert(QStringLiteral("admin"), true);
    if (!m_ended.isEmpty())
        command.insert(QStringLiteral("ended"), m_ended);
    result->extra.insert(QStringLiteral("command"), command);
}

}
