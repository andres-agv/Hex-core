#include "background_command.hpp"

#include <QDir>
#include <QFile>
#include <algorithm>
#include <QMutex>
#include <QProcess>
#include <QHash>

#include "powershell_script.hpp"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace hexcore::detail {

namespace {
QMutex g_lock;
QHash<qint64, BackgroundTask>& started() {
    static QHash<qint64, BackgroundTask> tasks;
    return tasks;
}
}

qint64 startInBackground(const QString& program, const QStringList& arguments, const QString& folder,
                         const QString& log, const QString& command, QString* error) {
    QProcess process;
    process.setStandardOutputFile(log, QIODevice::Append);
    process.setProgram(program);
    process.setArguments(arguments);
    process.setWorkingDirectory(folder.isEmpty() ? QDir::homePath() : folder);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setProcessEnvironment(quietEnvironment());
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
    trackBackground({pid, command, log, QDateTime::currentDateTime()});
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
    started().insert(task.pid, task);
#ifdef Q_OS_WIN
    letGo(task.pid);
    if (HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(task.pid)))
        held().insert(task.pid, handle);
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
    QMutexLocker lock(&g_lock);
    started().remove(pid);
#ifdef Q_OS_WIN
    letGo(pid);
#endif
    return code;
}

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
    // El campo 22 de /proc/<pid>/stat; el nombre (el 2) puede llevar espacios y
    // paréntesis, así que se cuenta desde el último.
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray line = stat.readAll();
    return line.mid(line.lastIndexOf(')') + 2).split(' ').value(19).toLongLong();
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
    return ::kill(pid_t(pid), 0) == 0;
#endif
}

void stopInBackground(qint64 pid) {
    {
        QMutexLocker lock(&g_lock);
        started().remove(pid);
    }
    if (!backgroundAlive(pid))
        return;
#ifdef Q_OS_WIN
    // Con /T, también lo que haya abierto (el comando corre dentro de PowerShell).
    QProcess::execute(QStringLiteral("taskkill"), {QStringLiteral("/PID"), QString::number(pid), QStringLiteral("/T"),
                                                   QStringLiteral("/F")});
    QMutexLocker lock(&g_lock);
    letGo(pid);
#else
    // Suelto, va en un grupo propio con lo que abra: se para el grupo entero.
    const pid_t group = ::getpgid(pid_t(pid));
    if (group > 1 && group != ::getpgrp())
        ::kill(-group, SIGTERM);
    ::kill(pid_t(pid), SIGTERM);
#endif
}

void stopAllInBackground() {
    QList<qint64> pids;
    {
        QMutexLocker lock(&g_lock);
        pids = started().keys();
    }
    for (qint64 pid : std::as_const(pids))
        stopInBackground(pid);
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
