#include "app_log.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <thread>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dbghelp.h>
#endif

namespace hexui {

namespace {

QMutex g_mutex;
QFile* g_file = nullptr;
QString g_dumpPath;

void write(const QString& line);

// Un volcado del proceso (la pila de cada hilo), para ver dónde se quedó la
// interfaz. Uno por ejecución.
void writeDump() {
#ifdef Q_OS_WIN
    if (g_dumpPath.isEmpty())
        return;
    const HANDLE file = CreateFileW(reinterpret_cast<const wchar_t*>(g_dumpPath.utf16()), GENERIC_WRITE, 0, nullptr,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                                      MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory),
                                      nullptr, nullptr, nullptr);
    CloseHandle(file);
    write(ok ? QStringLiteral("[warning] volcado guardado en %1").arg(g_dumpPath)
             : QStringLiteral("[warning] no se pudo guardar el volcado"));
#endif
}
QtMessageHandler g_previous = nullptr;
// Con esto basta para un día de uso; si se llena, se deja de escribir.
const qint64 kMaxBytes = 20 * 1024 * 1024;

void write(const QString& line) {
    QMutexLocker lock(&g_mutex);
    if (!g_file || g_file->size() > kMaxBytes)
        return;
    g_file->write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz ")) + line + QLatin1Char('\n'))
                      .toUtf8());
    g_file->flush();
}

void handler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    static const char* const names[] = {"debug", "warning", "critical", "fatal", "info"};
    write(QStringLiteral("[%1] %2").arg(QLatin1String(names[qBound(0, int(type), 4)]), message));
    if (g_previous)
        g_previous(type, context, message);
}

qint64 nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}

void startLog(const QString& path) {
    g_dumpPath = QFileInfo(path).dir().filePath(QStringLiteral("hex-core-cuelgue.dmp"));
    QFile::remove(path + QStringLiteral(".1"));
    QFile::rename(path, path + QStringLiteral(".1"));
    auto* file = new QFile(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Text)) {
        delete file;
        return;
    }
    {
        QMutexLocker lock(&g_mutex);
        g_file = file;
    }
    g_previous = qInstallMessageHandler(handler);
    write(QStringLiteral("Hex-core %1 arranca").arg(QCoreApplication::applicationVersion()));
}

void watchInterface() {
    static std::atomic<qint64> beat{nowMs()};
    auto* timer = new QTimer(QCoreApplication::instance());
    timer->setInterval(500);
    QObject::connect(timer, &QTimer::timeout, [] { beat = nowMs(); });
    timer->start();
    std::thread([] {
        bool stuck = false;
        bool dumped = false;
        qint64 since = 0;
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            const qint64 last = beat.load();
            const qint64 quiet = nowMs() - last;
            if (!stuck && quiet > 4000) {
                stuck = true;
                since = last;
                write(QStringLiteral("[warning] la interfaz no responde desde hace %1 s").arg(quiet / 1000));
            } else if (stuck && !dumped && quiet > 10000) {
                dumped = true;
                writeDump();
            } else if (stuck && quiet < 1500) {
                stuck = false;
                write(QStringLiteral("[warning] la interfaz vuelve a responder tras %1 s")
                          .arg((last - since) / 1000.0, 0, 'f', 1));
            }
        }
    }).detach();
}

}
