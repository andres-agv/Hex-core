#include "hexcore/installed_apps.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

#ifdef Q_OS_WIN
#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace hexcore {

namespace {

// Los escapes de un valor de .desktop: \s, \n, \t, \r y \\.
QString unescaped(const QString& value) {
    QString out;
    out.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value.at(i) != QLatin1Char('\\') || i + 1 == value.size()) {
            out += value.at(i);
            continue;
        }
        const QChar next = value.at(++i);
        if (next == QLatin1Char('s'))
            out += QLatin1Char(' ');
        else if (next == QLatin1Char('n'))
            out += QLatin1Char('\n');
        else if (next == QLatin1Char('t'))
            out += QLatin1Char('\t');
        else if (next == QLatin1Char('r'))
            out += QLatin1Char('\r');
        else if (next == QLatin1Char('\\'))
            out += QLatin1Char('\\');
        else
            out += QLatin1Char('\\') + next;
    }
    return out;
}

// La orden de `Exec`, partida en argumentos: entre comillas dobles va junto y
// la barra escapa el carácter siguiente. Los códigos de campo (%f, %U…) son
// para pasarle ficheros: aquí no se le pasa ninguno, y se quitan.
QStringList execArguments(const QString& exec) {
    QStringList parts;
    QString part;
    bool quoted = false;
    bool started = false;
    for (qsizetype i = 0; i < exec.size(); ++i) {
        const QChar c = exec.at(i);
        if (quoted) {
            if (c == QLatin1Char('\\') && i + 1 < exec.size())
                part += exec.at(++i);
            else if (c == QLatin1Char('"'))
                quoted = false;
            else
                part += c;
        } else if (c == QLatin1Char('"')) {
            quoted = started = true;
        } else if (c.isSpace()) {
            if (started || !part.isEmpty())
                parts.append(part);
            part.clear();
            started = false;
        } else {
            part += c;
        }
    }
    if (started || !part.isEmpty())
        parts.append(part);

    static const QString codes = QStringLiteral("fFuUdDnNvmick");
    QStringList arguments;
    for (const QString& given : std::as_const(parts)) {
        if (given.size() == 2 && given.at(0) == QLatin1Char('%') && codes.contains(given.at(1)))
            continue;
        QString argument;
        for (qsizetype i = 0; i < given.size(); ++i) {
            if (given.at(i) == QLatin1Char('%') && i + 1 < given.size()) {
                if (given.at(++i) == QLatin1Char('%'))
                    argument += QLatin1Char('%');
            } else {
                argument += given.at(i);
            }
        }
        arguments.append(argument);
    }
    return arguments;
}

#ifdef Q_OS_WIN
// COM en este hilo mientras dure: el menú de aplicaciones es una carpeta del
// shell. Si el hilo ya lo tenía en otro modo, se usa el que hay.
struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ~ComScope() {
        if (SUCCEEDED(hr))
            CoUninitialize();
    }
};
#endif

}

bool desktopEntry(const QString& path, const QString& locale, InstalledApp* app, QStringList* command) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    QTextStream in(&file);
    bool inEntry = false;
    QHash<QString, QString> values;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1Char('['))) {
            if (inEntry)
                break;
            inEntry = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (!inEntry || equals <= 0)
            continue;
        const QString key = line.left(equals).trimmed();
        if (!values.contains(key))
            values.insert(key, unescaped(line.mid(equals + 1).trimmed()));
    }
    const auto yes = [&](const char* key) {
        return values.value(QLatin1String(key)).compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
    };
    if (values.value(QStringLiteral("Type")) != QLatin1String("Application") || yes("NoDisplay") || yes("Hidden") ||
        yes("Terminal"))
        return false;
    QString name;
    const QString language = locale.section(QLatin1Char('_'), 0, 0);
    for (const QString& key : {QStringLiteral("Name[%1]").arg(locale), QStringLiteral("Name[%1]").arg(language),
                               QStringLiteral("Name")}) {
        name = values.value(key).trimmed();
        if (!name.isEmpty())
            break;
    }
    const QStringList arguments = execArguments(values.value(QStringLiteral("Exec")));
    if (name.isEmpty() || arguments.isEmpty() || arguments.first().isEmpty())
        return false;
    if (app)
        *app = {name, path};
    if (command)
        *command = arguments;
    return true;
}

#ifdef Q_OS_WIN

QList<InstalledApp> installedApps() {
    ComScope com;
    QList<InstalledApp> apps;
    IShellItem* folder = nullptr;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&folder))))
        return apps;
    IEnumShellItems* items = nullptr;
    if (SUCCEEDED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items)))) {
        IShellItem* item = nullptr;
        while (items->Next(1, &item, nullptr) == S_OK) {
            PWSTR name = nullptr;
            PWSTR id = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) &&
                SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id)))
                apps.append({QString::fromWCharArray(name).trimmed(), QString::fromWCharArray(id)});
            CoTaskMemFree(name);
            CoTaskMemFree(id);
            item->Release();
        }
        items->Release();
    }
    folder->Release();
    return apps;
}

bool launchApp(const InstalledApp& app, QString* why) {
    ComScope com;
    const std::wstring target = (QStringLiteral("shell:AppsFolder\\") + app.id).toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    // Sin diálogos de error de Windows (lo dice el modelo) y sin dejar nada a
    // medias al acabar el hilo.
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpFile = target.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info))
        return true;
    *why = QStringLiteral("Windows could not open it (error %1)").arg(GetLastError());
    return false;
}

#elif defined(Q_OS_LINUX)

QList<InstalledApp> installedApps() {
    QStringList roots{qEnvironmentVariable("XDG_DATA_HOME", QDir::homePath() + QStringLiteral("/.local/share"))};
    roots += qEnvironmentVariable("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share"))
                 .split(QLatin1Char(':'), Qt::SkipEmptyParts);
    const QString locale = QLocale::system().name();
    QList<InstalledApp> apps;
    // El mismo id en una carpeta anterior tapa al de las siguientes, también si
    // va oculto: así se quita un programa del menú.
    QSet<QString> seen;
    for (const QString& root : std::as_const(roots)) {
        const QDir base(root + QStringLiteral("/applications"));
        QDirIterator it(base.path(), {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString id = base.relativeFilePath(path).replace(QLatin1Char('/'), QLatin1Char('-'));
            if (seen.contains(id))
                continue;
            seen.insert(id);
            InstalledApp app;
            QStringList command;
            if (!desktopEntry(path, locale, &app, &command))
                continue;
            const QFileInfo program(command.first());
            if (program.isAbsolute() ? !program.isExecutable() : QStandardPaths::findExecutable(command.first()).isEmpty())
                continue;
            apps.append(app);
        }
    }
    return apps;
}

bool launchApp(const InstalledApp& app, QString* why) {
    QStringList command;
    if (!desktopEntry(app.id, QString(), nullptr, &command)) {
        *why = QStringLiteral("its menu entry is gone");
        return false;
    }
    if (QProcess::startDetached(command.first(), command.mid(1), QDir::homePath()))
        return true;
    *why = QStringLiteral("%1 could not be started").arg(command.first());
    return false;
}

#else

QList<InstalledApp> installedApps() {
    return {};
}

bool launchApp(const InstalledApp&, QString* why) {
    *why = QStringLiteral("opening programs is not supported on this system");
    return false;
}

#endif

}
