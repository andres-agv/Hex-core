#include "desktop_entry.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace hexui {

namespace {

// Un argumento de Exec entre comillas: \, ", ` y $ van escapados (especificación
// de Desktop Entry).
QString quoted(const QString& path) {
    QString out = path;
    for (const char* c : {"\\", "\"", "`", "$"})
        out.replace(QLatin1String(c), QLatin1Char('\\') + QLatin1String(c));
    return QLatin1Char('"') + out + QLatin1Char('"');
}

// Escribe `data` en `path` solo si es distinto de lo que ya hay.
bool writeIfChanged(const QString& path, const QByteArray& data, QString* error) {
    QFile current(path);
    if (current.open(QIODevice::ReadOnly) && current.readAll() == data)
        return true;
    current.close();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error)
            *error = QStringLiteral("cannot create %1").arg(QFileInfo(path).absolutePath());
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

}

bool installDesktopEntry(const QString& appImage, const QString& dataHome, QString* error) {
    if (appImage.isEmpty() || dataHome.isEmpty()) {
        if (error)
            *error = QStringLiteral("no AppImage or data folder");
        return false;
    }
    const QString id = QString::fromLatin1(kDesktopId);
    QFile icon(QStringLiteral(":/qt/qml/HexCore/assets/hex.png"));
    if (!icon.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("the icon is missing from the program");
        return false;
    }
    const QDir home(dataHome);
    if (!writeIfChanged(home.filePath(QStringLiteral("icons/hicolor/256x256/apps/%1.png").arg(id)), icon.readAll(), error))
        return false;
    const QString entry = QStringLiteral(
                              "[Desktop Entry]\n"
                              "Type=Application\n"
                              "Name=Hex\n"
                              "Comment=Local AI chat with the Héctor engine\n"
                              "Comment[es]=Chat de IA local con el motor Héctor\n"
                              "Exec=%1\n"
                              "Icon=%2\n"
                              // En X11 la ventana es («AppRun», «Hex-core»): se casa por la clase.
                              "StartupWMClass=Hex-core\n"
                              "Categories=Utility;\n"
                              "Terminal=false\n"
                              "X-AppImage-Version=%3\n")
                              .arg(quoted(appImage), id, QCoreApplication::applicationVersion());
    return writeIfChanged(home.filePath(QStringLiteral("applications/%1.desktop").arg(id)), entry.toUtf8(), error);
}

namespace {

QString autostartPath(const QString& configHome) {
    return QDir(configHome).filePath(QStringLiteral("autostart/%1.desktop").arg(QLatin1String(kDesktopId)));
}

QString autostartEntry(const QString& program) {
    return QStringLiteral("[Desktop Entry]\n"
                          "Type=Application\n"
                          "Name=Hex\n"
                          "Exec=%1 --background\n"
                          "Icon=%2\n"
                          "Terminal=false\n"
                          "X-GNOME-Autostart-enabled=true\n")
        .arg(quoted(program), QLatin1String(kDesktopId));
}

}

bool installAutostartEntry(const QString& program, const QString& configHome, QString* error) {
    if (program.isEmpty() || configHome.isEmpty()) {
        if (error)
            *error = QStringLiteral("no program or config folder");
        return false;
    }
    return writeIfChanged(autostartPath(configHome), autostartEntry(program).toUtf8(), error);
}

bool removeAutostartEntry(const QString& configHome) {
    QFile entry(autostartPath(configHome));
    return !entry.exists() || entry.remove();
}

bool hasAutostartEntry(const QString& configHome, const QString& program) {
    QFile entry(autostartPath(configHome));
    if (!entry.open(QIODevice::ReadOnly))
        return false;
    return program.isEmpty() || QString::fromUtf8(entry.readAll()) == autostartEntry(program);
}

}
