#include "hexcore/system_stats.hpp"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QSettings>
#include <QSysInfo>
#include <QThread>

#include <algorithm>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#endif

namespace hexcore {

namespace {

// Lo de cada proceso en una lectura: su programa, la memoria y el tiempo de
// procesador gastado hasta ahora (en la unidad del sistema).
struct ProcessSample {
    QString name;
    qint64 memory = 0;
    qint64 cpuTime = 0;
};

// Junta los procesos de cada programa; lo que gastó cada uno entre las dos
// lecturas, sobre lo que da de sí el equipo entero en ese rato (`capacity`).
QList<ProgramLoad> grouped(const QHash<qint64, ProcessSample>& before, const QHash<qint64, ProcessSample>& after,
                           double capacity) {
    QHash<QString, ProgramLoad> byName;
    for (auto it = after.cbegin(); it != after.cend(); ++it) {
        const ProcessSample& now = it.value();
        if (now.name.isEmpty())
            continue;
        ProgramLoad& load = byName[now.name.toLower()];
        if (load.name.isEmpty())
            load.name = now.name;
        ++load.processes;
        load.memory += now.memory;
        const auto was = before.constFind(it.key());
        if (was != before.cend() && was->name == now.name && capacity > 0)
            load.cpuPercent += std::max<qint64>(0, now.cpuTime - was->cpuTime) * 100.0 / capacity;
    }
    return byName.values();
}

}

#ifdef Q_OS_WIN

namespace {

qint64 fromFiletime(const FILETIME& time) {
    return qint64((quint64(time.dwHighDateTime) << 32) | time.dwLowDateTime);
}

QHash<qint64, ProcessSample> sampleProcesses() {
    QHash<qint64, ProcessSample> samples;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return samples;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        if (entry.th32ProcessID == 0)
            continue;
        ProcessSample sample;
        sample.name = QString::fromWCharArray(entry.szExeFile);
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID)) {
            FILETIME created, exited, kernel, user;
            if (GetProcessTimes(process, &created, &exited, &kernel, &user))
                sample.cpuTime = fromFiletime(kernel) + fromFiletime(user);
            PROCESS_MEMORY_COUNTERS_EX memory = {};
            memory.cb = sizeof(memory);
            if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
                sample.memory = qint64(memory.PrivateUsage);
            CloseHandle(process);
        }
        samples.insert(qint64(entry.th32ProcessID), sample);
    }
    CloseHandle(snapshot);
    return samples;
}

struct CpuTimes {
    qint64 idle = 0;
    qint64 total = 0;
};

CpuTimes cpuTimes() {
    FILETIME idle, kernel, user;
    if (!GetSystemTimes(&idle, &kernel, &user))
        return {};
    // El tiempo del núcleo incluye el de reposo.
    return {fromFiletime(idle), fromFiletime(kernel) + fromFiletime(user)};
}

void readFixed(SystemStats* stats) {
    stats->os = QSysInfo::prettyProductName();
    const QSettings cpu(QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"),
                        QSettings::NativeFormat);
    stats->cpuName = cpu.value(QStringLiteral("ProcessorNameString")).toString().simplified();
    MEMORYSTATUSEX memory = {};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        stats->memoryTotal = qint64(memory.ullTotalPhys);
        stats->memoryUsed = qint64(memory.ullTotalPhys - memory.ullAvailPhys);
    }
    stats->uptimeSeconds = qint64(GetTickCount64() / 1000);
    SYSTEM_POWER_STATUS power = {};
    if (GetSystemPowerStatus(&power)) {
        // 128: no hay batería; 255: no se sabe.
        stats->hasBattery = power.BatteryFlag != 128 && power.BatteryFlag != 255;
        stats->pluggedIn = power.ACLineStatus == 1;
        if (stats->hasBattery) {
            stats->batteryPercent = power.BatteryLifePercent <= 100 ? power.BatteryLifePercent : -1;
            stats->charging = (power.BatteryFlag & 8) != 0;
            if (!stats->pluggedIn && power.BatteryLifeTime != DWORD(-1))
                stats->batteryMinutesLeft = int(power.BatteryLifeTime / 60);
        }
    }
}

}

SystemSnapshot takeSnapshot(int sampleMs) {
    SystemSnapshot snapshot;
    snapshot.stats.threads = QThread::idealThreadCount();
    readFixed(&snapshot.stats);
    const CpuTimes cpuBefore = cpuTimes();
    const QHash<qint64, ProcessSample> before = sampleProcesses();
    QThread::msleep(ulong(std::max(sampleMs, 100)));
    const CpuTimes cpuAfter = cpuTimes();
    const QHash<qint64, ProcessSample> after = sampleProcesses();
    const qint64 total = cpuAfter.total - cpuBefore.total;
    if (total > 0)
        snapshot.stats.cpuPercent = std::clamp(100.0 * (1.0 - double(cpuAfter.idle - cpuBefore.idle) / total), 0.0, 100.0);
    // GetSystemTimes suma todos los hilos: es lo que da de sí el equipo.
    snapshot.programs = grouped(before, after, double(total));
    return snapshot;
}

#elif defined(Q_OS_LINUX)

namespace {

QByteArray readAll(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QHash<qint64, ProcessSample> sampleProcesses() {
    QHash<qint64, ProcessSample> samples;
    const qint64 page = sysconf(_SC_PAGESIZE);
    for (const QString& entry : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const qint64 pid = entry.toLongLong(&number);
        if (!number)
            continue;
        const QByteArray stat = readAll(QStringLiteral("/proc/%1/stat").arg(pid));
        const qsizetype open = stat.indexOf('('), close = stat.lastIndexOf(')');
        if (open < 0 || close < open)
            continue;
        ProcessSample sample;
        sample.name = QString::fromUtf8(stat.mid(open + 1, close - open - 1));
        const QList<QByteArray> fields = stat.mid(close + 2).split(' ');
        // Tras el nombre: estado (0) … utime (11) y stime (12), en tics.
        if (fields.size() > 12)
            sample.cpuTime = fields[11].toLongLong() + fields[12].toLongLong();
        const QList<QByteArray> statm = readAll(QStringLiteral("/proc/%1/statm").arg(pid)).split(' ');
        if (statm.size() > 1)
            sample.memory = statm[1].toLongLong() * page;
        samples.insert(pid, sample);
    }
    return samples;
}

struct CpuTimes {
    qint64 idle = 0;
    qint64 total = 0;
};

// La primera línea de /proc/stat: user nice system idle iowait irq softirq steal…
CpuTimes cpuTimes() {
    const QByteArray stat = readAll(QStringLiteral("/proc/stat"));
    const QList<QByteArray> fields = stat.left(stat.indexOf('\n')).simplified().split(' ');
    CpuTimes times;
    for (qsizetype i = 1; i < fields.size() && i <= 8; ++i) {
        const qint64 value = fields[i].toLongLong();
        times.total += value;
        if (i == 4 || i == 5)
            times.idle += value;
    }
    return times;
}

qint64 meminfo(const QByteArray& text, const char* key) {
    for (const QByteArray& line : text.split('\n'))
        if (line.startsWith(key))
            return line.mid(qstrlen(key)).simplified().split(' ').value(0).toLongLong() * 1024;
    return -1;
}

void readFixed(SystemStats* stats) {
    stats->os = QSysInfo::prettyProductName();
    for (const QByteArray& line : readAll(QStringLiteral("/proc/cpuinfo")).split('\n'))
        if (line.startsWith("model name")) {
            stats->cpuName = QString::fromUtf8(line.mid(line.indexOf(':') + 1)).simplified();
            break;
        }
    const QByteArray memory = readAll(QStringLiteral("/proc/meminfo"));
    stats->memoryTotal = std::max<qint64>(0, meminfo(memory, "MemTotal:"));
    const qint64 available = meminfo(memory, "MemAvailable:");
    if (available >= 0)
        stats->memoryUsed = stats->memoryTotal - available;
    stats->swapTotal = meminfo(memory, "SwapTotal:");
    const qint64 swapFree = meminfo(memory, "SwapFree:");
    if (stats->swapTotal >= 0 && swapFree >= 0)
        stats->swapUsed = stats->swapTotal - swapFree;
    stats->uptimeSeconds = qint64(readAll(QStringLiteral("/proc/uptime")).split(' ').value(0).toDouble());
    const QDir supplies(QStringLiteral("/sys/class/power_supply"));
    for (const QString& name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const auto value = [&](const char* file) {
            return QString::fromUtf8(readAll(supplies.filePath(name + QLatin1Char('/') + QLatin1String(file)))).trimmed();
        };
        const QString type = value("type");
        if (type == QLatin1String("Mains")) {
            stats->pluggedIn = stats->pluggedIn || value("online") == QLatin1String("1");
        } else if (type == QLatin1String("Battery") && value("scope") != QLatin1String("Device")) {
            stats->hasBattery = true;
            bool ok = false;
            const int capacity = value("capacity").toInt(&ok);
            if (ok)
                stats->batteryPercent = capacity;
            const QString status = value("status");
            stats->charging = status == QLatin1String("Charging");
            // Lo que queda: energía (o carga) entre lo que gasta ahora.
            const double energy = value("energy_now").toDouble(), power = value("power_now").toDouble();
            const double charge = value("charge_now").toDouble(), current = value("current_now").toDouble();
            if (status == QLatin1String("Discharging")) {
                if (energy > 0 && power > 0)
                    stats->batteryMinutesLeft = int(energy / power * 60);
                else if (charge > 0 && current > 0)
                    stats->batteryMinutesLeft = int(charge / current * 60);
            }
        }
    }
}

}

SystemSnapshot takeSnapshot(int sampleMs) {
    SystemSnapshot snapshot;
    snapshot.stats.threads = QThread::idealThreadCount();
    readFixed(&snapshot.stats);
    const CpuTimes cpuBefore = cpuTimes();
    const QHash<qint64, ProcessSample> before = sampleProcesses();
    QThread::msleep(ulong(std::max(sampleMs, 100)));
    const CpuTimes cpuAfter = cpuTimes();
    const QHash<qint64, ProcessSample> after = sampleProcesses();
    const qint64 total = cpuAfter.total - cpuBefore.total;
    if (total > 0)
        snapshot.stats.cpuPercent = std::clamp(100.0 * (1.0 - double(cpuAfter.idle - cpuBefore.idle) / total), 0.0, 100.0);
    // Los tics de /proc/stat suman todos los procesadores, como los de cada proceso.
    snapshot.programs = grouped(before, after, double(total));
    return snapshot;
}

#else

SystemSnapshot takeSnapshot(int) {
    SystemSnapshot snapshot;
    snapshot.stats.os = QSysInfo::prettyProductName();
    snapshot.stats.threads = QThread::idealThreadCount();
    return snapshot;
}

#endif

}
