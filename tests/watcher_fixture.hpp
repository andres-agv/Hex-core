// Lo común a las pruebas de los observadores: scripts cortos para cada sistema
// y saber si un proceso sigue vivo.
#pragma once

#include <QString>

#include "hexcore/watchers.hpp"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <csignal>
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
    return ::kill(pid_t(pid), 0) == 0;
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
