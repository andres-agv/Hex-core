// Lo común a las pruebas de los observadores: scripts cortos para cada sistema
// y saber si un proceso sigue vivo.
#pragma once

#include <QFile>
#include <QRegularExpression>
#include <QString>

#include "hexcore/watchers.hpp"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <csignal>
#include <unistd.h>
#endif

inline bool alive(qint64 pid) {
#ifdef Q_OS_WIN
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (!handle)
        return false;
    DWORD code = 0;
    const bool running = GetExitCodeProcess(handle, &code) && code == STILL_ACTIVE;
    CloseHandle(handle);
    return running;
#else
    // Un zombi, que nadie ha recogido, ya no cuenta.
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return false;
    const QByteArray line = stat.readAll();
    return !line.isEmpty() && line.mid(line.lastIndexOf(')') + 2, 1) != "Z";
#endif
}

// Lo mata desde fuera de Hex, solo a él.
inline void cut(qint64 pid) {
#ifdef Q_OS_WIN
    if (HANDLE handle = OpenProcess(PROCESS_TERMINATE, FALSE, DWORD(pid))) {
        TerminateProcess(handle, 1);
        CloseHandle(handle);
    }
#else
    ::kill(pid_t(pid), SIGKILL);
#endif
}

// Dice `text` y se queda vigilando sin acabar.
inline QString watching(const QString& text) {
#ifdef Q_OS_WIN
    return QStringLiteral("Write-Output '%1'; Start-Sleep -Seconds 120").arg(text);
#else
    return QStringLiteral("echo '%1'; sleep 120").arg(text);
#endif
}

// Abre otro proceso, dice su número («hijo N.») y ninguno acaba. En Linux,
// además, el de dentro no hace caso de SIGTERM.
inline QString stubborn() {
#ifdef Q_OS_WIN
    return QStringLiteral("$p = Start-Process ping -ArgumentList '-n','120','127.0.0.1' -PassThru -WindowStyle Hidden; "
                          "Write-Output \"hijo $($p.Id).\"; Start-Sleep -Seconds 120");
#else
    return QStringLiteral("trap '' TERM; sh -c 'trap \"\" TERM; echo \"hijo $$.\"; while :; do sleep 1; done'");
#endif
}

#ifndef Q_OS_WIN
// Deja abierto otro proceso en un grupo suyo («hijo N.»). Con `ends`, acaba y lo
// deja ahí; si no, se queda vigilando.
inline QString escaping(bool ends = false) {
    return QStringLiteral("setsid sleep 300 & echo \"hijo $!.\"; ") +
           (ends ? QStringLiteral("sleep 1") : QStringLiteral("while :; do sleep 1; done"));
}
#endif

// El número que dijo su hijo; 0 si aún no lo ha dicho.
inline qint64 childIn(const QString& output) {
    static const QRegularExpression said(QStringLiteral("hijo (\\d+)\\."));
    return said.match(output).captured(1).toLongLong();
}

// Dice `text` y acaba con ese código.
inline QString ending(const QString& text, int code) {
#ifdef Q_OS_WIN
    return QStringLiteral("Write-Output '%1'; exit %2").arg(text).arg(code);
#else
    return QStringLiteral("echo '%1'; exit %2").arg(text).arg(code);
#endif
}

inline hexcore::Watcher wanted(const QString& name, const QString& command,
                               const QString& mode = QStringLiteral("until_done"), int minutes = 0,
                               qint64 conversation = 1) {
    hexcore::Watcher w;
    w.name = name;
    w.purpose = QStringLiteral("Mirar ") + name;
    w.command = command;
    w.mode = mode;
    w.minutes = minutes;
    w.conversation = conversation;
    return w;
}
