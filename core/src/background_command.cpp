#include "background_command.hpp"

#include <QDir>
#include <QFile>
#include <algorithm>
#include <QMutex>
#include <QProcess>
#include <QHash>
#include <QUuid>

#include "powershell_script.hpp"
#include "process_stopper.hpp"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace hexcore::detail {

namespace {
QMutex g_lock;
QHash<qint64, BackgroundTask>& started() {
    static QHash<qint64, BackgroundTask> tasks;
    return tasks;
}
}

QString newMark() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

qint64 startInBackground(const QString& program, const QStringList& arguments, const QString& folder,
                         const QString& log, const QString& command, QString* error, const QString& mark) {
    QProcess process;
    process.setStandardOutputFile(log, QIODevice::Append);
    process.setProgram(program);
    process.setArguments(arguments);
    process.setWorkingDirectory(folder.isEmpty() ? QDir::homePath() : folder);
    process.setStandardInputFile(QProcess::nullDevice());
    const QString own = mark.isEmpty() ? newMark() : mark;
    QProcessEnvironment environment = quietEnvironment();
    environment.insert(QLatin1String(kMarkName), own);
    process.setProcessEnvironment(environment);
#ifdef Q_OS_WIN
    // Sin ventana de consola; lo que abra una ventana propia la abre igual.
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
#endif
    qint64 pid = 0;
    if (!process.startDetached(&pid) || pid <= 0) {
        *error = process.errorString();
        return 0;
    }
    trackBackground({pid, command, log, QDateTime::currentDateTime(), 0, 0, own});
    return pid;
}

#ifdef Q_OS_WIN
QString shellProgram() {
    return QStringLiteral("powershell.exe");
}
QStringList shellArguments(const QString& command, const QString& exitFile) {
    return {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-OutputFormat"),
            QStringLiteral("Text"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
            QStringLiteral("-EncodedCommand"), encodedPowershell(powershellScript(command, {}, exitFile))};
}
#else
QString shellProgram() {
    return QStringLiteral("/bin/sh");
}
QStringList shellArguments(const QString& command, const QString& exitFile) {
    if (exitFile.isEmpty())
        return {QStringLiteral("-c"), command};
    QString file = exitFile;
    file.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    // El salto de línea: un comando que acabe en un comentario o en un `<<FIN` se
    // comería el paréntesis y no llegaría a correr.
    return {QStringLiteral("-c"), QStringLiteral("(%1\n) 2>&1; echo $? > '%2'").arg(command, file)};
}
#endif

#ifdef Q_OS_WIN
// Cada proceso lanzado, cogido hasta saber cómo acabó: soltarlo antes perdería
// su código, y Windows podría darle su número a otro.
QHash<qint64, HANDLE>& held() {
    static QHash<qint64, HANDLE> handles;
    return handles;
}
void letGo(qint64 pid) {
    if (HANDLE handle = held().take(pid))
        CloseHandle(handle);
}
#endif

void trackBackground(const BackgroundTask& task) {
    QMutexLocker lock(&g_lock);
    BackgroundTask kept = task;
    if (kept.begun == 0)
        kept.begun = processStarted(task.pid);
    if (kept.group == 0)
        kept.group = processGroup(task.pid);
    started().insert(task.pid, kept);
#ifdef Q_OS_WIN
    letGo(task.pid);
    if (HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(task.pid)))
        held().insert(task.pid, handle);
#endif
}

BackgroundTask backgroundTask(qint64 pid) {
    QMutexLocker lock(&g_lock);
    return started().value(pid);
}

void forgetBackground(qint64 pid) {
    QMutexLocker lock(&g_lock);
    started().remove(pid);
#ifdef Q_OS_WIN
    letGo(pid);
#endif
}

std::optional<int> exitCodeOf(qint64 pid, const QString& exitFile) {
    std::optional<int> code;
    QFile file(exitFile);
    if (file.open(QIODevice::ReadOnly)) {
        const QString said = QString::fromLatin1(file.readAll()).trimmed();
        bool number = false;
        if (const int value = said.toInt(&number); number)
            code = value;
#ifdef Q_OS_WIN
        // Acabó con un `exit` suyo: el código lo tiene el proceso.
        QMutexLocker lock(&g_lock);
        DWORD value = 0;
        if (said == QLatin1String("exit") && held().value(pid) && GetExitCodeProcess(held().value(pid), &value))
            code = int(value);
#endif
    }
    forgetBackground(pid);
    return code;
}

#ifndef Q_OS_WIN
// Los campos de /proc/<pid>/stat desde el 3 (el estado); vacío si no está. El
// nombre (el 2) puede llevar espacios y paréntesis: se cuenta desde el último.
static QList<QByteArray> statFrom3(qint64 pid) {
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return {};
    const QByteArray line = stat.readAll();
    return line.mid(line.lastIndexOf(')') + 2).split(' ');
}
#endif

qint64 processStarted(qint64 pid) {
    if (pid <= 0)
        return 0;
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!handle)
        return 0;
    FILETIME created{}, ended{}, kernel{}, user{};
    const bool known = GetProcessTimes(handle, &created, &ended, &kernel, &user);
    CloseHandle(handle);
    return known ? (qint64(created.dwHighDateTime) << 32) | created.dwLowDateTime : 0;
#else
    return statFrom3(pid).value(19).toLongLong();
#endif
}

bool sameProcess(qint64 pid, qint64 begun) {
    return begun != 0 && processStarted(pid) == begun && backgroundAlive(pid);
}

QString logTail(const QString& path, int chars) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // Una letra ocupa hasta cuatro bytes; la que se corte al principio sobra.
    file.seek(qMax<qint64>(0, file.size() - (qint64(chars) + 1) * 4));
    QString text = QString::fromUtf8(file.readAll());
    text.remove(QChar(0xFEFF));
    return (text.size() > chars ? QStringLiteral("…") + text.right(chars) : text).trimmed();
}

bool backgroundAlive(qint64 pid) {
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!handle)
        return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(handle, &code) && code == STILL_ACTIVE;
    CloseHandle(handle);
    return alive;
#else
    // Un zombi ya acabó, aunque nadie lo haya recogido.
    const QByteArray state = statFrom3(pid).value(0);
    return !state.isEmpty() && state != "Z" && state != "X";
#endif
}

bool stopInBackground(qint64 pid) {
    const BackgroundTask task = backgroundTask(pid);
    return task.pid == 0 || stopAndWait({task});
}

void stopAllInBackground() {
    QList<BackgroundTask> tasks;
    {
        QMutexLocker lock(&g_lock);
        tasks = started().values();
    }
    if (!stopAndWait(tasks))
        qWarning("comandos: alguno de los que seguían en marcha no se ha podido parar");
}

QString stopHint(qint64 pid) {
#ifdef Q_OS_WIN
    return QStringLiteral("taskkill /PID %1 /T /F").arg(pid);
#else
    return QStringLiteral("kill -TERM -- -$(ps -o pgid= -p %1 | tr -d ' ')").arg(pid);
#endif
}

QString waitHint(qint64 pid) {
#ifdef Q_OS_WIN
    return QStringLiteral("Wait-Process -Id %1 -Timeout 25 -ErrorAction SilentlyContinue (waits up to 25 seconds; "
                          "run it again to wait more)").arg(pid);
#else
    return QStringLiteral("for i in $(seq 25); do kill -0 %1 2>/dev/null || break; sleep 1; done (waits up to 25 "
                          "seconds; run it again to wait more)").arg(pid);
#endif
}

QProcessEnvironment quietEnvironment() {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    environment.insert(QStringLiteral("GCM_INTERACTIVE"), QStringLiteral("never"));
    environment.insert(QStringLiteral("GIT_ASKPASS"), QString());
    environment.insert(QStringLiteral("SSH_ASKPASS"), QString());
    return environment;
}

}
