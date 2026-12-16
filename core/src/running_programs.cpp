#include "hexcore/running_programs.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QThread>

#include <filesystem>


#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <restartmanager.h>
#include <tlhelp32.h>
#elif defined(Q_OS_LINUX)
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif

namespace hexcore {

namespace {

// Lo que se mira de una carpeta como mucho: más es lento y no dice más.
const int kMaxFiles = 5000;
// Lo que se espera a que se cierre solo antes de terminarlo.
const int kGraceMs = 5000;

bool sameName(const QString& a, const QString& b) {
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

// Lo que no se cierra aunque lo pidan: sin ello el sistema o la sesión se caen.
const QStringList& systemNames() {
    static const QStringList names{
#ifdef Q_OS_WIN
        "system", "registry", "smss.exe", "csrss.exe", "wininit.exe", "winlogon.exe", "services.exe", "lsass.exe",
        "svchost.exe", "dwm.exe", "explorer.exe", "fontdrvhost.exe", "sihost.exe", "ctfmon.exe", "taskhostw.exe",
        "runtimebroker.exe", "spoolsv.exe", "msmpeng.exe", "searchindexer.exe", "audiodg.exe", "lsaiso.exe"
#else
        "systemd", "init", "dbus-daemon", "dbus-broker", "Xorg", "Xwayland", "gnome-shell", "kwin_wayland",
        "kwin_x11", "plasmashell", "gdm", "sddm", "lightdm", "pipewire", "pulseaudio", "wireplumber", "sshd"
#endif
    };
    return names;
}

}

QString programList(const QList<RunningProgram>& programs) {
    QStringList parts;
    for (const RunningProgram& program : programs)
        parts.append(QStringLiteral("%1 (pid %2)").arg(program.name).arg(program.pid));
    return parts.join(QStringLiteral(", "));
}

bool sameProgram(const RunningProgram& seen, const RunningProgram& now) {
    return seen.pid == now.pid && sameName(seen.name, now.name) && seen.path == now.path &&
           (seen.started == 0 || now.started == 0 || seen.started == now.started);
}

QString closeRefusal(const RunningProgram& program) {
    if (program.pid == QCoreApplication::applicationPid())
        return QStringLiteral("it is Hex itself");
    if (program.name.startsWith(QLatin1String("helios_runtime"), Qt::CaseInsensitive))
        return QStringLiteral("it is the model engine Hex is using");
    for (const QString& name : systemNames())
        if (sameName(program.name, name))
            return QStringLiteral("it is part of the operating system");
    // Por la carpeta no: en Windows PowerShell o el Bloc de notas están en
    // System32, y en Linux casi todo en /usr. Lo que protege es la lista de
    // arriba y que sea de esta sesión y de esta persona.
#ifdef Q_OS_WIN
    DWORD session = 0, own = 0;
    if (program.pid <= 4 || !ProcessIdToSessionId(DWORD(program.pid), &session) ||
        !ProcessIdToSessionId(GetCurrentProcessId(), &own) || session != own)
        return QStringLiteral("it belongs to the system or to another user");
#elif defined(Q_OS_LINUX)
    if (program.pid <= 1 || program.path.isEmpty())
        return QStringLiteral("it is part of the operating system");
    QFile status(QStringLiteral("/proc/%1/status").arg(program.pid));
    if (status.open(QIODevice::ReadOnly)) {
        for (const QByteArray& line : status.readAll().split('\n')) {
            if (!line.startsWith("Uid:"))
                continue;
            const QList<QByteArray> ids = line.mid(4).simplified().split(' ');
            if (ids.isEmpty() || ids.first().toUInt() != uint(getuid()))
                return QStringLiteral("it belongs to another user or to the system");
        }
    }
#endif
    return {};
}

#ifdef Q_OS_WIN

namespace {

// Cuándo arrancó el proceso de ese manejador; 0 si no se deja saber.
qint64 startOf(HANDLE process) {
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user))
        return 0;
    return qint64((quint64(created.dwHighDateTime) << 32) | created.dwLowDateTime);
}

// El ejecutable y el arranque de un proceso, si se dejan saber.
void describe(DWORD pid, RunningProgram* program) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return;
    wchar_t buffer[MAX_PATH * 4];
    DWORD size = DWORD(std::size(buffer));
    if (QueryFullProcessImageNameW(process, 0, buffer, &size))
        program->path = QDir::fromNativeSeparators(QString::fromWCharArray(buffer, int(size)));
    program->started = startOf(process);
    CloseHandle(process);
}

// Los ficheros de unas rutas: la ruta si es un fichero, lo de dentro si es una
// carpeta, sin seguir enlaces y hasta el tope.
std::vector<std::wstring> filesIn(const QStringList& paths) {
    namespace fs = std::filesystem;
    std::vector<std::wstring> files;
    for (const QString& given : paths) {
        const QString path = QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(given)));
        std::error_code error;
        const fs::path root(path.toStdWString());
        if (!fs::is_directory(fs::symlink_status(root, error))) {
            files.push_back(root.wstring());
            continue;
        }
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end;
             !error && it != end && int(files.size()) < kMaxFiles; it.increment(error)) {
            if (it->is_regular_file(error))
                files.push_back(it->path().wstring());
        }
    }
    return files;
}

}

QList<RunningProgram> runningPrograms() {
    QList<RunningProgram> programs;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return programs;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        RunningProgram program;
        program.pid = qint64(entry.th32ProcessID);
        program.name = QString::fromWCharArray(entry.szExeFile);
        describe(entry.th32ProcessID, &program);
        programs.append(program);
    }
    CloseHandle(snapshot);
    return programs;
}

bool runningProgram(qint64 pid, RunningProgram* program) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    bool found = false;
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        if (qint64(entry.th32ProcessID) != pid)
            continue;
        program->pid = pid;
        program->name = QString::fromWCharArray(entry.szExeFile);
        program->path.clear();
        program->started = 0;
        describe(entry.th32ProcessID, program);
        found = true;
        break;
    }
    CloseHandle(snapshot);
    return found;
}

QList<RunningProgram> programsUsing(const QStringList& paths) {
    QList<RunningProgram> programs;
    const std::vector<std::wstring> files = filesIn(paths);
    if (files.empty())
        return programs;
    DWORD session = 0;
    wchar_t key[CCH_RM_SESSION_KEY + 1] = {};
    if (RmStartSession(&session, 0, key) != ERROR_SUCCESS)
        return programs;
    bool registered = true;
    for (size_t at = 0; at < files.size() && registered; at += 500) {
        std::vector<LPCWSTR> names;
        for (size_t i = at; i < qMin(files.size(), at + 500); ++i)
            names.push_back(files[i].c_str());
        registered = RmRegisterResources(session, UINT(names.size()), names.data(), 0, nullptr, 0, nullptr) ==
                     ERROR_SUCCESS;
    }
    std::vector<RM_PROCESS_INFO> found;
    UINT needed = 0, have = 0;
    DWORD reasons = 0;
    DWORD result = registered ? RmGetList(session, &needed, &have, nullptr, &reasons) : ERROR_INVALID_PARAMETER;
    for (int tries = 0; result == ERROR_MORE_DATA && tries < 3; ++tries) {
        found.resize(needed + 8);
        have = UINT(found.size());
        result = RmGetList(session, &needed, &have, found.data(), &reasons);
    }
    RmEndSession(session);
    if (result != ERROR_SUCCESS)
        return programs;
    QSet<qint64> seen;
    for (UINT i = 0; i < have; ++i) {
        const qint64 pid = found[i].Process.dwProcessId;
        if (seen.contains(pid))
            continue;
        seen.insert(pid);
        RunningProgram program;
        if (!runningProgram(pid, &program)) {
            program.pid = pid;
            program.name = QString::fromWCharArray(found[i].strAppName);
        }
        programs.append(program);
    }
    return programs;
}

bool closeProgram(const RunningProgram& program, QString* why) {
    HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                 DWORD(program.pid));
    if (!process) {
        if (GetLastError() == ERROR_INVALID_PARAMETER)
            return true;   // ya no está
        *why = QStringLiteral("Windows did not allow it (it may need administrator rights)");
        return false;
    }
    // El manejador ya es de un proceso concreto: si no arrancó cuando el que
    // se vio, el número es ahora de otro y no se toca.
    const qint64 started = startOf(process);
    if (program.started != 0 && started != 0 && started != program.started) {
        CloseHandle(process);
        *why = QStringLiteral("that process number now belongs to another program, so it was left alone");
        return false;
    }
    // Primero, como si se pulsara la X de sus ventanas.
    struct Windows {
        DWORD pid;
        int closed = 0;
    } windows{DWORD(program.pid)};
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto* windows = reinterpret_cast<Windows*>(data);
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (owner == windows->pid && IsWindowVisible(window) && !GetWindow(window, GW_OWNER)) {
            PostMessageW(window, WM_CLOSE, 0, 0);
            ++windows->closed;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&windows));
    bool gone = windows.closed > 0 && WaitForSingleObject(process, kGraceMs) == WAIT_OBJECT_0;
    if (!gone) {
        if (!TerminateProcess(process, 1) && WaitForSingleObject(process, 0) != WAIT_OBJECT_0) {
            *why = QStringLiteral("Windows did not allow it (it may need administrator rights)");
            CloseHandle(process);
            return false;
        }
        gone = WaitForSingleObject(process, kGraceMs) == WAIT_OBJECT_0;
    }
    CloseHandle(process);
    if (!gone)
        *why = QStringLiteral("it is still running after being told to end");
    return gone;
}

#elif defined(Q_OS_LINUX)

namespace {

bool inside(const QString& path, const QStringList& targets) {
    for (const QString& target : targets)
        if (path == target || path.startsWith(target + QLatin1Char('/')))
            return true;
    return false;
}

bool alive(qint64 pid) {
    if (::kill(pid_t(pid), 0) != 0 && errno == ESRCH)
        return false;
    // Un proceso ya acabado que nadie ha recogido (zombi) no tiene nada abierto.
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return false;
    const QByteArray line = stat.readAll();
    const qsizetype close = line.lastIndexOf(')');
    return close < 0 || line.mid(close + 2, 1) != "Z";
}

// Cuándo arrancó, en tics desde el arranque del equipo (el campo 22 de
// /proc/<pid>/stat; tras el nombre entre paréntesis van del 3 en adelante).
qint64 startOf(qint64 pid) {
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray line = stat.readAll();
    const QList<QByteArray> fields = line.mid(line.lastIndexOf(')') + 2).split(' ');
    return fields.size() > 19 ? fields[19].toLongLong() : 0;
}

}

bool runningProgram(qint64 pid, RunningProgram* program) {
    const QString base = QStringLiteral("/proc/%1").arg(pid);
    QFile comm(base + QLatin1String("/comm"));
    if (pid <= 0 || !comm.open(QIODevice::ReadOnly))
        return false;
    program->pid = pid;
    program->name = QString::fromUtf8(comm.readAll()).trimmed();
    program->path = QFileInfo(base + QLatin1String("/exe")).symLinkTarget();
    if (!program->path.isEmpty())
        program->name = QFileInfo(program->path).fileName();
    program->started = startOf(pid);
    return true;
}

QList<RunningProgram> runningPrograms() {
    QList<RunningProgram> programs;
    for (const QString& name : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const qint64 pid = name.toLongLong(&number);
        RunningProgram program;
        if (number && alive(pid) && runningProgram(pid, &program))
            programs.append(program);
    }
    return programs;
}

QList<RunningProgram> programsUsing(const QStringList& paths) {
    QStringList targets;
    for (const QString& path : paths) {
        const QFileInfo info(path);
        targets.append(info.exists() ? info.canonicalFilePath() : QDir::cleanPath(path));
    }
    targets.removeAll(QString());
    QList<RunningProgram> programs;
    const QStringList pids = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& name : pids) {
        bool number = false;
        const qint64 pid = name.toLongLong(&number);
        if (!number)
            continue;
        const QString base = QStringLiteral("/proc/") + name;
        bool uses = inside(QFileInfo(base + QLatin1String("/exe")).symLinkTarget(), targets);
        const QFileInfoList fds = QDir(base + QLatin1String("/fd")).entryInfoList(QDir::Files | QDir::System);
        for (qsizetype i = 0; !uses && i < fds.size(); ++i)
            uses = inside(fds[i].symLinkTarget(), targets);
        if (!uses) {
            QFile maps(base + QLatin1String("/maps"));
            if (maps.open(QIODevice::ReadOnly))
                for (const QByteArray& line : maps.readAll().split('\n')) {
                    const qsizetype slash = line.indexOf('/');
                    if (slash >= 0 && inside(QString::fromUtf8(line.mid(slash)), targets)) {
                        uses = true;
                        break;
                    }
                }
        }
        RunningProgram program;
        if (uses && runningProgram(pid, &program))
            programs.append(program);
    }
    return programs;
}

bool closeProgram(const RunningProgram& program, QString* why) {
    if (!alive(program.pid))
        return true;
    // Otro arranque: el número es ahora de otro proceso y no se toca.
    const qint64 started = startOf(program.pid);
    if (program.started != 0 && started != 0 && started != program.started) {
        *why = QStringLiteral("that process number now belongs to another program, so it was left alone");
        return false;
    }
    if (::kill(pid_t(program.pid), SIGTERM) != 0 && errno == EPERM) {
        *why = QStringLiteral("the system did not allow it");
        return false;
    }
    QElapsedTimer clock;
    clock.start();
    while (alive(program.pid) && clock.elapsed() < kGraceMs)
        QThread::msleep(100);
    if (alive(program.pid)) {
        ::kill(pid_t(program.pid), SIGKILL);
        clock.restart();
        while (alive(program.pid) && clock.elapsed() < kGraceMs)
            QThread::msleep(100);
    }
    if (alive(program.pid)) {
        *why = QStringLiteral("it is still running after being told to end");
        return false;
    }
    return true;
}

#else

QList<RunningProgram> runningPrograms() { return {}; }
bool runningProgram(qint64, RunningProgram*) { return false; }
QList<RunningProgram> programsUsing(const QStringList&) { return {}; }
bool closeProgram(const RunningProgram&, QString* why) {
    *why = QStringLiteral("closing programs is not supported on this system yet");
    return false;
}

#endif

}
