#include "process_stopper.hpp"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QThread>

#include <algorithm>
#include <vector>

#include "background_command.hpp"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <cerrno>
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
bool groupAlive(qint64) {
    return false;
}
#else
qint64 processGroup(qint64 pid) {
    const pid_t group = pid > 0 ? ::getpgid(pid_t(pid)) : -1;
    return group > 1 && group != ::getpgrp() ? qint64(group) : 0;
}
bool groupAlive(qint64 group) {
    if (group <= 1 || (::kill(pid_t(-group), 0) != 0 && errno == ESRCH))
        return false;
    // Alguien hay, pero `kill` cuenta también los zombis: donde nadie los recoge
    // (un contenedor sin init) se quedarían para siempre.
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    return std::any_of(pids.cbegin(), pids.cend(), [group](const QString& name) {
        bool number = false;
        const qint64 pid = name.toLongLong(&number);
        return number && ::getpgid(pid_t(pid)) == pid_t(group) && backgroundAlive(pid);
    });
}
#endif

ProcessStopper::ProcessStopper(qint64 pid)
    : m_pid(pid), m_begun(processStarted(pid)), m_group(backgroundGroup(pid)) {
    if (m_group == 0)
        m_group = processGroup(pid);
    end(false);
}

bool ProcessStopper::anyoneLeft() const {
    return sameProcess(m_pid, m_begun) || groupAlive(m_group);
}

void ProcessStopper::end(bool force) {
    m_forced = force;
    m_since.start();
#ifdef Q_OS_WIN
    if (!sameProcess(m_pid, m_begun))
        return;
    // Con /T, también lo que haya abierto (el comando corre dentro de PowerShell).
    QProcess taskkill;
    taskkill.setProgram(QStringLiteral("taskkill"));
    taskkill.setArguments({QStringLiteral("/PID"), QString::number(m_pid), QStringLiteral("/T"), QStringLiteral("/F")});
    taskkill.setStandardOutputFile(QProcess::nullDevice());
    taskkill.setStandardErrorFile(QProcess::nullDevice());
    taskkill.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
    taskkill.startDetached();
#else
    const int signal = force ? SIGKILL : SIGTERM;
    if (groupAlive(m_group))
        ::kill(pid_t(-m_group), signal);
    if (sameProcess(m_pid, m_begun))
        ::kill(pid_t(m_pid), signal);
#endif
}

bool ProcessStopper::over() {
    if (!anyoneLeft()) {
        forgetBackground(m_pid);
        return true;
    }
    if (m_since.elapsed() >= (m_forced ? kAgainMs : kGraceMs))
        end(true);
    return false;
}

bool stopAndWait(const QList<qint64>& pids) {
    std::vector<ProcessStopper> left(pids.cbegin(), pids.cend());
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
