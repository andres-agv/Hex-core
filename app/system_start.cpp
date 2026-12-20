#include "system_start.hpp"

#include "desktop_entry.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace hexui {

namespace {

#if defined(Q_OS_WIN)
const QString kRunValue = QStringLiteral("Hex");

QString runCommand(const QString& program) {
    return QLatin1Char('"') + QDir::toNativeSeparators(program) + QStringLiteral("\" --background");
}
#endif

}

SystemStart::SystemStart(const QString& program, const QString& place, QObject* parent)
    : QObject(parent), m_program(program), m_place(place) {}

QString SystemStart::installedProgram() {
#if defined(Q_OS_WIN)
    const QString exe = QCoreApplication::applicationFilePath();
    return QFileInfo::exists(QFileInfo(exe).dir().filePath(QStringLiteral("unins000.exe"))) ? exe : QString();
#elif defined(Q_OS_LINUX)
    return qEnvironmentVariable("APPIMAGE");
#else
    return {};
#endif
}

QString SystemStart::defaultPlace() {
#if defined(Q_OS_WIN)
    return QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
#else
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
#endif
}

bool SystemStart::isRegistered() const {
    if (m_program.isEmpty())
        return false;
#if defined(Q_OS_WIN)
    return QSettings(m_place, QSettings::NativeFormat).value(kRunValue).toString() == runCommand(m_program);
#else
    return hasAutostartEntry(m_place, m_program);
#endif
}

bool SystemStart::apply(bool on) const {
    if (m_program.isEmpty())
        return false;
#if defined(Q_OS_WIN)
    QSettings run(m_place, QSettings::NativeFormat);
    if (on)
        run.setValue(kRunValue, runCommand(m_program));
    else
        run.remove(kRunValue);
    run.sync();
    return run.status() == QSettings::NoError;
#else
    QString error;
    if (!on)
        return removeAutostartEntry(m_place);
    if (!installAutostartEntry(m_program, m_place, &error)) {
        qWarning("No se pudo apuntar Hex en el inicio de sesión: %s", qPrintable(error));
        return false;
    }
    return true;
#endif
}

void SystemStart::follow(hexcore::Settings& settings) {
    if (m_program.isEmpty())
        return;
    // Al arrancar también: si Hex se movió, la entrada apunta al sitio nuevo.
    apply(settings.startWithSystem());
    connect(&settings, &hexcore::Settings::startWithSystemChanged, this,
            [this, &settings] { apply(settings.startWithSystem()); });
}

}
