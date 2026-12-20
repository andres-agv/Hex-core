#include "background_command.hpp"

#include <QDir>
#include <algorithm>
#include <QMutex>
#include <QProcess>
#include <QHash>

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
    QMutexLocker lock(&g_lock);
    started().insert(pid, {pid, command, log, QDateTime::currentDateTime()});
    return pid;
}

QList<BackgroundTask> runningInBackground() {
    QList<BackgroundTask> tasks;
    {
        QMutexLocker lock(&g_lock);
        tasks = started().values();
    }
    QList<BackgroundTask> alive;
    for (const BackgroundTask& task : std::as_const(tasks)) {
        if (backgroundAlive(task.pid)) {
            alive.append(task);
            continue;
        }
        QMutexLocker lock(&g_lock);
        started().remove(task.pid);
    }
    std::sort(alive.begin(), alive.end(),
              [](const BackgroundTask& a, const BackgroundTask& b) { return a.started < b.started; });
    return alive;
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
