#include "process_stopper.hpp"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace hexcore::detail {

namespace {
// Cada cuánto se insiste con el que no muere ni obligado.
constexpr int kAgainMs = 1000;
// Cuándo se deja de esperar: uno atascado en el disco no muere hasta que este conteste.
constexpr int kGiveUpMs = 10000;
}

#ifdef Q_OS_WIN

qint64 processGroup(qint64) {
    return 0;
}

QList<BackgroundTask> aliveOf(const BackgroundTask& task) {
    return sameProcess(task.pid, task.begun) ? QList<BackgroundTask>{task} : QList<BackgroundTask>();
}

#else

qint64 processGroup(qint64 pid) {
    const pid_t group = pid > 0 ? ::getpgid(pid_t(pid)) : -1;
    return group > 1 && group != ::getpgrp() ? qint64(group) : 0;
}

namespace {
// Si lleva esa marca en el entorno con el que arrancó. El de otro usuario no se
// puede leer: no se da por suyo.
bool carries(qint64 pid, const QByteArray& mark) {
    QFile environ(QStringLiteral("/proc/%1/environ").arg(pid));
    return environ.open(QIODevice::ReadOnly) && (QByteArray(1, '\0') + environ.readAll()).contains(mark);
}
}

QList<BackgroundTask> aliveOf(const BackgroundTask& task) {
    const QByteArray mark =
        task.mark.isEmpty() ? QByteArray() : '\0' + QByteArray(kMarkName) + '=' + task.mark.toLatin1() + '\0';
    QList<BackgroundTask> all, marked;
    QSet<qint64> groups;
    if (task.group > 1)
        groups.insert(task.group);
    for (const QString& name : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        BackgroundTask one;
        one.pid = name.toLongLong();
        if (one.pid <= 1 || one.pid == ::getpid())
            continue;
        one.group = processGroup(one.pid);
        all.append(one);
        if (!mark.isEmpty() && !groups.contains(one.group) && carries(one.pid, mark)) {
            marked.append(one);
            // Un grupo con alguien suyo dentro es suyo entero.
            if (one.group > 1)
                groups.insert(one.group);
        }
    }
    QList<BackgroundTask> alive;
    for (BackgroundTask& one : all) {
        const bool its = (one.pid == task.pid && sameProcess(task.pid, task.begun)) || groups.contains(one.group) ||
                         std::any_of(marked.cbegin(), marked.cend(), [&](const auto& m) { return m.pid == one.pid; });
        // Un zombi no cuenta: donde nadie los recoge (un contenedor sin init) se
        // quedarían para siempre.
        if (its && backgroundAlive(one.pid) && (one.begun = processStarted(one.pid)) != 0)
            alive.append(one);
    }
    return alive;
}

#endif

ProcessStopper::ProcessStopper(const BackgroundTask& task) : m_task(task) {
    if (m_task.group == 0 && sameProcess(m_task.pid, m_task.begun))
        m_task.group = processGroup(m_task.pid);
    end(false);
}

void ProcessStopper::end(bool force) {
    m_forced = force;
    m_since.start();
    m_left = aliveOf(m_task);
#ifdef Q_OS_WIN
    if (m_left.isEmpty())
        return;
    // Con /T, también lo que haya abierto (el comando corre dentro de PowerShell).
    QProcess taskkill;
    taskkill.setProgram(QStringLiteral("taskkill"));
    taskkill.setArguments(
        {QStringLiteral("/PID"), QString::number(m_task.pid), QStringLiteral("/T"), QStringLiteral("/F")});
    taskkill.setStandardOutputFile(QProcess::nullDevice());
    taskkill.setStandardErrorFile(QProcess::nullDevice());
    taskkill.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
    taskkill.startDetached();
#else
    const int signal = force ? SIGKILL : SIGTERM;
    // Cada grupo de una vez: si muriera antes lo de dentro, el `sh` de fuera
    // llegaría a apuntar un código, como si hubiera acabado solo.
    QSet<qint64> groups;
    for (const BackgroundTask& one : std::as_const(m_left))
        if (one.group > 1 && !groups.contains(one.group)) {
            groups.insert(one.group);
            ::kill(pid_t(-one.group), signal);
        }
    for (const BackgroundTask& one : std::as_const(m_left))
        if (one.group <= 1 && sameProcess(one.pid, one.begun))
            ::kill(pid_t(one.pid), signal);
#endif
}

bool ProcessStopper::over() {
    const auto alive = [](const BackgroundTask& one) { return sameProcess(one.pid, one.begun); };
    if (std::none_of(m_left.cbegin(), m_left.cend(), alive)) {
        // Los que había han muerto: por si abrieron otros mientras tanto.
        m_left = aliveOf(m_task);
        if (m_left.isEmpty()) {
            if (backgroundTask(m_task.pid).mark == m_task.mark)
                forgetBackground(m_task.pid);
            return true;
        }
    }
    if (m_since.elapsed() >= (m_forced ? kAgainMs : kGraceMs))
        end(true);
    return false;
}

bool stopAndWait(const QList<BackgroundTask>& tasks) {
    std::vector<ProcessStopper> left(tasks.cbegin(), tasks.cend());
    QElapsedTimer clock;
    clock.start();
    while (true) {
        left.erase(std::remove_if(left.begin(), left.end(), [](ProcessStopper& one) { return one.over(); }), left.end());
        if (left.empty() || clock.elapsed() >= kGiveUpMs)
            return left.empty();
        QThread::msleep(20);
    }
}

}
