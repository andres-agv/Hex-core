#include "hexcore/system_monitor.hpp"

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>

#include "disk_walk.hpp"

namespace hexcore {

using detail::sizeText;

namespace {

// Cuánto se mide lo que usa el procesador.
const int kSampleMs = 1000;
// Cuántos programas de cada lista.
const int kTop = 8;

QString duration(qint64 seconds) {
    const qint64 days = seconds / 86400, hours = seconds % 86400 / 3600, minutes = seconds % 3600 / 60;
    if (days > 0)
        return QStringLiteral("%1 d %2 h").arg(days).arg(hours);
    if (hours > 0)
        return QStringLiteral("%1 h %2 min").arg(hours).arg(minutes);
    return QStringLiteral("%1 min").arg(minutes);
}

QString percent(double value) {
    return value < 10 ? QString::number(value, 'f', 1) + QLatin1Char('%')
                      : QString::number(qRound(value)) + QLatin1Char('%');
}

// Lo que no hay que proponer cerrar: Hex y el motor que hace hablar al modelo.
QString note(const QString& name) {
    const QString lower = name.toLower();
    if (lower.startsWith(QLatin1String("helios_runtime")))
        return QStringLiteral(" (the engine running you, the model)");
    if (lower.startsWith(QLatin1String("hex-core")))
        return QStringLiteral(" (Hex itself)");
    return {};
}

// La gráfica no cambia: se mira una vez (en Linux puede lanzar nvidia-smi).
GpuInfo machineGpu() {
    static const GpuInfo gpu = detectGpu();
    return gpu;
}

QString table(QList<ProgramLoad> programs, bool byCpu) {
    std::sort(programs.begin(), programs.end(), [byCpu](const ProgramLoad& a, const ProgramLoad& b) {
        return byCpu ? a.cpuPercent > b.cpuPercent : a.memory > b.memory;
    });
    QString text = QStringLiteral("| program | processes | memory | processor |\n|---|---|---|---|\n");
    int rows = 0;
    for (const ProgramLoad& program : std::as_const(programs)) {
        if (rows == kTop || (byCpu && program.cpuPercent < 0.5) || (!byCpu && program.memory <= 0))
            break;
        text += QStringLiteral("| %1%2 | %3 | %4 | %5 |\n")
                    .arg(program.name, note(program.name))
                    .arg(program.processes)
                    .arg(sizeText(program.memory), percent(program.cpuPercent));
        ++rows;
    }
    return rows == 0 ? QString() : text;
}

}

SystemMonitor::SystemMonitor(QObject* parent) : AsyncTool(parent), m_sampler([] { return takeSnapshot(kSampleMs); }) {}

ToolInfo SystemMonitor::info() const {
    return {QStringLiteral("system_status"), tr("Computer status"),
            tr("Tells how the computer is doing: how much processor and memory are in use, the battery and the "
               "programs that use the most. It only reads."),
            false, QString(), QStringLiteral("cpu")};
}

QJsonArray SystemMonitor::declarations() const {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("system_status")},
                     {QStringLiteral("description"),
                      QStringLiteral("Measures this computer for a second: system, processor and how much of it "
                                     "is in use, memory, graphics card, battery, and the programs using the most "
                                     "memory and processor right now.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"), QJsonObject{}},
                                  {QStringLiteral("required"), QJsonArray{}}}}}}}};
}

QString SystemMonitor::instructions() const {
    return QStringLiteral(
        "You can see how this computer is doing with system_status: processor and memory use, battery, and "
        "which programs use the most. Use it when the person asks why the computer is slow, what uses memory "
        "or processor, about the battery or about the computer itself. The figures are of this moment. To "
        "free memory or processor, suggest closing the programs that use the most, never Hex or its engine; "
        "if the person wants it and you have close_programs, close them by name (they are asked first).\n");
}

ToolActivity SystemMonitor::writing() const {
    return {tr("Looking at the computer…"), QStringLiteral("computer")};
}

ToolActivity SystemMonitor::running(const ToolCall&) const {
    return {tr("Measuring the computer…"), QStringLiteral("computer")};
}

ToolActivity SystemMonitor::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("computer")};
}

QString SystemMonitor::unavailable() const {
    return QStringLiteral("Error: the computer's status cannot be read in this conversation: the person has not "
                          "turned that on.");
}

QString SystemMonitor::describe(const SystemSnapshot& snapshot, const GpuInfo& gpu) {
    const SystemStats& s = snapshot.stats;
    QString text;
    text += QStringLiteral("Computer: %1").arg(s.os.isEmpty() ? QStringLiteral("unknown system") : s.os);
    if (s.uptimeSeconds >= 0)
        text += QStringLiteral(", on for %1 since it was last started").arg(duration(s.uptimeSeconds));
    text += QStringLiteral(".\nProcessor: %1, %2 threads")
                .arg(s.cpuName.isEmpty() ? QStringLiteral("unknown") : s.cpuName)
                .arg(s.threads);
    if (s.cpuPercent >= 0)
        text += QStringLiteral("; %1 in use now").arg(percent(s.cpuPercent));
    text += QStringLiteral(".\n");
    if (s.memoryTotal > 0)
        text += QStringLiteral("Memory: %1 of %2 in use (%3).\n")
                    .arg(sizeText(s.memoryUsed), sizeText(s.memoryTotal),
                         percent(100.0 * double(s.memoryUsed) / double(s.memoryTotal)));
    if (s.swapTotal > 0)
        text += QStringLiteral("Swap: %1 of %2 in use.\n").arg(sizeText(std::max<qint64>(0, s.swapUsed)), sizeText(s.swapTotal));
    if (!gpu.name.isEmpty())
        text += gpu.vramBytes > 0
                    ? QStringLiteral("Graphics card: %1, %2 of its own memory (how much is in use is not measured).\n")
                          .arg(gpu.name, sizeText(gpu.vramBytes))
                    : QStringLiteral("Graphics card: %1.\n").arg(gpu.name);
    if (!s.hasBattery) {
        text += QStringLiteral("Battery: none (a desktop computer, or it is not reported).\n");
    } else {
        QStringList battery;
        if (s.batteryPercent >= 0)
            battery.append(QStringLiteral("%1%").arg(s.batteryPercent));
        battery.append(s.pluggedIn ? (s.charging ? QStringLiteral("plugged in and charging")
                                                 : QStringLiteral("plugged in"))
                                   : QStringLiteral("running on battery"));
        if (!s.pluggedIn && s.batteryMinutesLeft >= 0)
            battery.append(QStringLiteral("about %1 left").arg(duration(qint64(s.batteryMinutesLeft) * 60)));
        text += QStringLiteral("Battery: %1.\n").arg(battery.join(QStringLiteral(", ")));
    }
    const QString memory = table(snapshot.programs, false);
    if (!memory.isEmpty())
        text += QStringLiteral("\nPrograms using the most memory (all their processes together):\n") + memory;
    const QString cpu = table(snapshot.programs, true);
    text += cpu.isEmpty() ? QStringLiteral("\nNo program used a noticeable share of the processor in that second.\n")
                          : QStringLiteral("\nPrograms using the most processor in that second (share of the whole "
                                           "processor):\n") + cpu;
    text += QStringLiteral("\nTemperatures are not measured. Free disk space is told by disk_overview.");
    return text;
}

void SystemMonitor::run(const ToolCall& call, const ToolContext&) {
    begin();
    const Back back = backToTool();
    const Sampler sampler = m_sampler;
    const bool gpuKnown = m_gpuKnown;
    const GpuInfo gpu = m_gpu;
    work([this, back, call, sampler, gpuKnown, gpu] {
        ToolResult result = resultFor(call);
        result.text = describe(sampler(), gpuKnown ? gpu : machineGpu());
        back([this, result] {
            emit finished(result);
        });
    });
}

}
