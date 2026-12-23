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

#include "background_command.hpp"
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
// Lo que se deja en marcha: cuánto se espera antes de contarle al modelo cómo va.
const int kBackgroundWaitMs = 8000;
// Lo que no acaba en este tiempo (un servidor, una compilación larga) sigue en
// marcha y el modelo recupera el turno: ve cómo va, lo espera o lo para.
const int kHandOverMs = 30000;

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
// `sink`: adónde va cada línea; vacío, a la salida del proceso. `exitFile`: dónde
// deja su código de salida al acabar (lo que corre suelto no lo devuelve).
QString powershellScript(const QString& command, const QString& sink = {}, const QString& exitFile = {}) {
    // Un programa con su ruta entre comillas (`"C:\Program Files\…\mvn.cmd" -v`)
    // en PowerShell es una cadena, no algo que ejecutar: los modelos lo escriben
    // así (como en cmd) y falla siempre. Se le pone el `&` que le falta.
    static const QRegularExpression quotedProgram(
        QStringLiteral(R"(^\s*(["'])[^"']+\.(exe|cmd|bat|com|ps1)\1)"), QRegularExpression::CaseInsensitiveOption);
    QString literal = quotedProgram.match(command).hasMatch() ? QStringLiteral("& ") + command.trimmed() : command;
    literal.replace(QLatin1Char('\''), QStringLiteral("''"));
    const QString script = QStringLiteral("[Console]::OutputEncoding = [Text.Encoding]::UTF8\n"
                          "$ProgressPreference = 'SilentlyContinue'\n"
                          // curl y wget son alias de Invoke-WebRequest en PowerShell 5.1,
                          // que no entiende sus opciones (`curl -s` falla siempre): si
                          // está el programa de verdad, se usa ese.
                          "foreach ($hexName in 'curl', 'wget') {\n"
                          "  if ((Test-Path \"Alias:$hexName\") -and (Get-Command \"$hexName.exe\" -CommandType "
                          "Application -ErrorAction SilentlyContinue)) { Remove-Item \"Alias:$hexName\" -Force }\n"
                          "}\n"
                          "$hexErrors = $Error.Count\n"
                          "$hexFailed = $false\n"
                          "& {\n"
                          "  try { & ([ScriptBlock]::Create('%1')) }\n"
                          "  catch { $_; $script:hexFailed = $true }\n"
                          // Lo que un programa escribe en stderr llega como error
                          // (NativeCommandError) aunque acabe bien (git clone, java
                          // -version): sale como su texto y no cuenta como fallo; de
                          // eso ya se encarga su código de salida.
                          "} *>&1 | ForEach-Object {\n"
                          "  if ($_ -is [Management.Automation.ErrorRecord] -and "
                          "$_.FullyQualifiedErrorId -like 'NativeCommandError*') { $_.Exception.Message } else { $_ }\n"
                          "} | Out-String -Stream -Width 200%2\n"
                          "if ($LASTEXITCODE) { %3 $LASTEXITCODE }\n"
                          "$hexNew = $Error.Count - $hexErrors\n"
                          "if ($hexNew -gt 0) { $hexNew = @($Error | Select-Object -First $hexNew | Where-Object "
                          "{ $_.FullyQualifiedErrorId -notlike 'NativeCommandError*' }).Count }\n"
                          "if ($hexFailed -or $hexNew -gt 0) { %3 1 }\n")
                          .arg(literal, sink, exitFile.isEmpty() ? QStringLiteral("exit") : QStringLiteral("hexExit"));
    if (exitFile.isEmpty())
        return script;
    QString file = QDir::toNativeSeparators(exitFile);
    file.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QStringLiteral("function hexExit([int]$code) { Set-Content -LiteralPath '%1' -Value $code -Encoding ASCII; "
                          "exit $code }\n")
               .arg(file) +
           script + QStringLiteral("hexExit 0\n");
}
QString encoded(const QString& script) {
    const QByteArray utf16(reinterpret_cast<const char*>(script.utf16()), script.size() * 2);
    return QString::fromLatin1(utf16.toBase64());
}
#endif

// El intérprete y sus argumentos para un comando sin elevar.
#ifdef Q_OS_WIN
const QString kShell = QStringLiteral("powershell.exe");
QStringList shellArguments(const QString& command, const QString& exitFile = {}) {
    return {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-OutputFormat"),
            QStringLiteral("Text"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
            QStringLiteral("-EncodedCommand"), encoded(powershellScript(command, {}, exitFile))};
}
#else
const QString kShell = QStringLiteral("/bin/sh");
QStringList shellArguments(const QString& command, const QString& exitFile = {}) {
    if (exitFile.isEmpty())
        return {QStringLiteral("-c"), command};
    QString file = exitFile;
    file.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return {QStringLiteral("-c"), QStringLiteral("(%1) 2>&1; echo $? > '%2'").arg(command, file)};
}
#endif

#ifndef Q_OS_WIN
// Sin elevar: el proceso es nuestro y su salida se lee aquí. `folder`: dónde
// corre (vacío, la carpeta personal).
Outcome runPlain(const QString& command, const QString& folder, Log& log, const std::shared_ptr<std::atomic_bool>& stop,
                 const QString& program = {}, const QStringList& prefix = {}) {
    Outcome out;
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setWorkingDirectory(folder.isEmpty() ? QDir::homePath() : folder);
    process.setProcessEnvironment(detail::quietEnvironment());
#ifdef Q_OS_WIN
    Q_UNUSED(prefix);
    // Sin ventana de consola: la salida se ve en el panel.
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
#endif
    process.setProgram(program.isEmpty() ? kShell : program);
    process.setArguments(prefix + shellArguments(command));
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
#endif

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

// El final de la salida, sin la línea del comando, que el modelo ya conoce.
QString commandOutput(const QString& log) {
    const QString output = tail(log);
    const qsizetype start = output.indexOf(QLatin1Char('\n'));
    return output.startsWith(QLatin1String("> ")) ? (start < 0 ? QString() : output.mid(start + 1).trimmed()) : output;
}

}

CommandRunner::CommandRunner(QObject* parent) : ConfirmedTool(parent) {
    m_logFolder = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/hex-commands");
}

CommandRunner::~CommandRunner() {
    stopWork();
    detail::stopAllInBackground();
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
                             "call it directly, without asking them yourself first. Each call is a new shell: "
                             "what one sets (environment variables, PATH, the current folder) is gone in the next. "
                             "Use full paths, the folder parameter, or several steps in one command.")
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
                       {QStringLiteral("folder"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                    {QStringLiteral("description"),
                                     QStringLiteral("Absolute path of the folder to run it in (a project's folder, "
                                                    "for example). Without it, the person's home folder.")}}},
                       {QStringLiteral("background"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                                    {QStringLiteral("description"),
                                     QStringLiteral("true for something that keeps running and does not end by "
                                                    "itself (a server, a program with a window): it is started, and "
                                                    "after a few seconds you get what it wrote so far and whether it "
                                                    "is still running.")}}},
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
               "get around a tool that refused something. Each command starts fresh: give folder instead of cd. "
               "For something that does not end by itself (a server, a program with a window) set background to "
               "true; then stop it with the command it tells you when you no longer need it. Read the result "
               "before going on: say what happened, and if it failed, why.\n")
        .arg(shell, elevate);
}

ToolActivity CommandRunner::writing() const {
    return {tr("Writing the command…"), QStringLiteral("command")};
}

ToolActivity CommandRunner::running(const ToolCall&) const {
    return {tr("Running the command…"), QStringLiteral("command")};
}

ToolActivity CommandRunner::afterwards() const {
    return {tr("Reading what the command printed…"), QStringLiteral("command")};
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
    m_background = call.arguments.value(QLatin1String("background")).toBool();
    m_folder = call.arguments.value(QLatin1String("folder")).toString().trimmed();
    if (!m_folder.isEmpty()) {
        const QFileInfo folder(m_folder);
        if (!folder.isAbsolute() || !folder.isDir()) {
            *error = QStringLiteral("Error: folder %1 is not an existing folder on this computer. Give its absolute "
                                    "path, or create it first.")
                         .arg(m_folder);
            return false;
        }
        m_folder = folder.absoluteFilePath();
    }
    if (m_admin && m_background) {
        *error = QStringLiteral("Error: something left running in the background cannot run as administrator. Run "
                                "it without admin, or without background.");
        return false;
    }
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
    if (!m_folder.isEmpty())
        text = (text.isEmpty() ? QString() : text + QLatin1Char('\n')) + tr("In %1").arg(native(m_folder));
    if (m_background)
        text = (text.isEmpty() ? QString() : text + QLatin1Char('\n')) +
               tr("It stays running in the background until it is stopped.");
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
    // Sin administrador corre suelto: si no acaba a tiempo, sigue en marcha
    // y el modelo recupera el turno (`background` solo espera menos).
    if (!m_admin)
        return performDetached(work, failed, m_background ? kBackgroundWaitMs : kHandOverMs);
    Outcome out;
    // Elevado, el proceso lo lanza el sistema: la carpeta va dentro del comando.
#ifdef Q_OS_WIN
    if (m_admin) {
        const QString inFolder = m_folder.isEmpty() ? m_command
                                                    : QStringLiteral("Set-Location -LiteralPath '%1'; %2")
                                                          .arg(QString(m_folder).replace(QLatin1Char('\''), QStringLiteral("''")), m_command);
        out = runElevated(inFolder, m_log, work.stop);
    }
#else
    log.open();
    const QString quotedFolder = QString(m_folder).replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    const QString inFolder =
        m_folder.isEmpty() ? m_command : QStringLiteral("cd '%1' && %2").arg(quotedFolder, m_command);
    out = runPlain(inFolder, {}, log, work.stop, QStringLiteral("pkexec"), {QStringLiteral("/bin/sh")});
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
    const QString output = commandOutput(m_log);
    m_output = output;
    text += output.isEmpty() ? QStringLiteral(" It wrote nothing.")
                             : QStringLiteral(" Its output (the end, if long):\n```\n%1\n```").arg(output);
    text += QStringLiteral("\nThe person sees the command and its output in the chat.");
    return text;
}

// Sin administrador: se lanza suelto, con su salida y, al acabar, su código
// en ficheros. Si acaba en `waitMs`, como siempre; si no, sigue en marcha (en
// el lateral, donde la persona puede pararlo) y el modelo sabe cómo va, dónde
// leer más, cómo esperarlo y cómo pararlo.
QString CommandRunner::performDetached(const Work& work, bool* failed, int waitMs) {
    QString error;
    const QString exitFile = m_log + QStringLiteral(".exit");
    const qint64 pid = detail::startInBackground(kShell, shellArguments(m_command, exitFile), m_folder, m_log,
                                                 m_command, &error);
    if (!pid) {
        m_ended = QStringLiteral("error");
        *failed = true;
        return QStringLiteral("Error: the command could not start: %1.").arg(error);
    }
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < waitMs && detail::backgroundAlive(pid) && !(work.stop && *work.stop))
        QThread::msleep(200);
    if (work.stop && *work.stop) {
        detail::stopInBackground(pid);
        m_ended = QStringLiteral("stopped");
        *failed = true;
        m_output = commandOutput(m_log);
        return QStringLiteral("The person stopped it before it finished.");
    }
    const bool alive = detail::backgroundAlive(pid);
    m_output = commandOutput(m_log);
    QString text;
    if (alive) {
        m_ended = QStringLiteral("background");
        text = (m_background ? QStringLiteral("It is running in the background (process %1) after %2 seconds.")
                             : QStringLiteral("It had not finished after %2 seconds, so it goes on running in the "
                                              "background (process %1): you have the turn back."))
                   .arg(pid)
                   .arg(waitMs / 1000);
        text += m_output.isEmpty() ? QStringLiteral(" It has written nothing yet.")
                                   : QStringLiteral(" What it wrote so far:\n```\n%1\n```").arg(m_output);
        text += QStringLiteral("\nIts output keeps going to %1: read the end of that file to see how it goes. When it "
                               "ends, its exit code is written to %2. To wait for it: %3. To stop it: %4")
                    .arg(native(m_log), native(exitFile), detail::waitHint(pid), detail::stopHint(pid));
        text += QStringLiteral("\nThe person sees it in the chat and in the side panel, and can stop it there.");
        return text;
    }
    // Acabó: su código, del fichero (sin él, lo cortó algo de fuera).
    QFile code(exitFile);
    bool known = false;
    if (code.open(QIODevice::ReadOnly))
        m_exitCode = QString::fromLatin1(code.readAll()).trimmed().toInt(&known);
    code.close();
    QFile::remove(exitFile);
    if (!known)
        m_exitCode = -1;
    *failed = m_exitCode != 0;
    text = known ? QStringLiteral("It finished with exit code %1%2.")
                       .arg(m_exitCode)
                       .arg(m_exitCode == 0 ? QStringLiteral(" (success)") : QStringLiteral(" (it failed)"))
                 : QStringLiteral("It ended without an exit code (something outside stopped it).");
    text += m_output.isEmpty() ? QStringLiteral(" It wrote nothing.")
                               : QStringLiteral(" Its output (the end, if long):\n```\n%1\n```").arg(m_output);
    text += QStringLiteral("\nThe person sees the command and its output in the chat.");
    return text;
}

// Su ficha en el chat: el comando, lo que escribió (el final, si es largo) y
// cómo acabó. Se guarda con la conversación y se despliega al pulsarla.
void CommandRunner::performed(const ToolCall& call, ToolResult* result) {
    QJsonObject command{{QStringLiteral("command"), m_command},
                        {QStringLiteral("why"), call.arguments.value(QLatin1String("why")).toString().trimmed()},
                        {QStringLiteral("output"), m_output},
                        {QStringLiteral("exit"), m_exitCode},
                        {QStringLiteral("failed"), result->failed}};
    if (m_admin)
        command.insert(QStringLiteral("admin"), true);
    if (!m_folder.isEmpty())
        command.insert(QStringLiteral("folder"), native(m_folder));
    if (!m_ended.isEmpty())
        command.insert(QStringLiteral("ended"), m_ended);
    result->extra.insert(QStringLiteral("command"), command);
}

}
