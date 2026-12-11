#include "hexcore/trash_tool.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QVariantMap>

#include "disk_walk.hpp"

namespace hexcore {

using namespace detail;

namespace {

// Cuántas cosas de una vez: con más, la persona ya no lee la lista.
const int kMaxPaths = 40;
// Lo que se tarda como mucho en medir lo que se va a mandar.
const int kMeasureMs = 20000;

QString clean(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

bool same(const QString& a, const QString& b) {
#ifdef Q_OS_WIN
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

// `path` es `folder` o está dentro.
bool within(const QString& path, const QString& folder) {
    if (folder.isEmpty())
        return false;
    const QString base = folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/');
    return same(path, folder) || same(path.left(base.size()), base);
}

QString env(const char* name) {
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? QString() : clean(value);
}

}

TrashTool::TrashTool(QObject* parent) : ChatTool(parent) {
    m_pool.setMaxThreadCount(1);
    m_mover = [](const QString& path, QString* why) {
        QFile file(path);
        if (file.moveToTrash())
            return true;
        *why = file.errorString();
        return false;
    };
}

TrashTool::~TrashTool() {
    cancel();
    m_pool.waitForDone();
}

QString TrashTool::refusal(const QString& given) {
    const QString path = clean(given);
    const QFileInfo info(path);
    if (given.trimmed().isEmpty() || !info.isAbsolute())
        return QStringLiteral("it is not a full path");
    if (!info.exists() && !info.isSymLink())
        return QStringLiteral("it does not exist");
    // La raíz de un disco.
    if (info.isRoot())
        return QStringLiteral("it is a whole drive");
    for (const QStorageInfo& volume : QStorageInfo::mountedVolumes())
        if (same(path, clean(volume.rootPath())))
            return QStringLiteral("it is a whole drive");
    // El sistema: la carpeta y todo lo de dentro.
    QStringList system{env("SystemRoot")};
#ifndef Q_OS_WIN
    system += {QStringLiteral("/usr"), QStringLiteral("/etc"), QStringLiteral("/bin"), QStringLiteral("/sbin"),
               QStringLiteral("/lib"), QStringLiteral("/lib64"), QStringLiteral("/boot"), QStringLiteral("/proc"),
               QStringLiteral("/sys"), QStringLiteral("/dev"), QStringLiteral("/System"), QStringLiteral("/Library")};
#endif
    for (const QString& folder : std::as_const(system))
        if (within(path, folder))
            return QStringLiteral("it is part of the operating system");
    // Carpetas que son de todos los programas o de la persona: la carpeta
    // entera no, lo de dentro sí.
    const QString home = clean(QDir::homePath());
    QStringList whole{env("ProgramFiles"), env("ProgramFiles(x86)"), env("ProgramData"), env("APPDATA"),
                      env("LOCALAPPDATA"), home};
#ifndef Q_OS_WIN
    whole += {QStringLiteral("/home"), QStringLiteral("/var"), QStringLiteral("/opt"), QStringLiteral("/root"),
              QStringLiteral("/Users"), QStringLiteral("/Applications")};
#endif
    for (const auto where : {QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation,
                             QStandardPaths::DownloadLocation, QStandardPaths::PicturesLocation,
                             QStandardPaths::MoviesLocation, QStandardPaths::MusicLocation,
                             QStandardPaths::TempLocation, QStandardPaths::GenericDataLocation,
                             QStandardPaths::GenericCacheLocation})
        whole.append(clean(QStandardPaths::writableLocation(where)));
    for (const QString& folder : std::as_const(whole))
        if (!folder.isEmpty() && same(path, folder))
            return QStringLiteral("it is a folder that programs or the person need as a whole (what is inside "
                                  "it can be sent, one thing at a time)");
    // Lo que contiene la carpeta de la persona (C:\Users, /home).
    if (within(home, path))
        return QStringLiteral("it contains the person's own folder");
    return {};
}

ToolInfo TrashTool::info() const {
    return {QStringLiteral("trash"), tr("Move to the recycle bin"),
            tr("Sends the files and folders you approve to the recycle bin. It shows you the list first and "
               "does nothing until you accept."),
            true};
}

QJsonArray TrashTool::declarations() const {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{
             {QStringLiteral("name"), QStringLiteral("move_to_trash")},
             {QStringLiteral("description"),
              QStringLiteral("Sends files or folders to the recycle bin (they can be restored from it). The person "
                             "is shown the list and must accept before anything is moved.")},
             {QStringLiteral("parameters"),
              QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                          {QStringLiteral("properties"),
                           QJsonObject{{QStringLiteral("paths"),
                                        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                    {QStringLiteral("items"),
                                                     QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                                                    {QStringLiteral("description"),
                                                     QStringLiteral("Full paths of the files or folders to send.")}}}}},
                          {QStringLiteral("required"), QJsonArray{QStringLiteral("paths")}}}}}}}};
}

QString TrashTool::instructions() const {
    return QStringLiteral(
        "You can send files and folders to the recycle bin with move_to_trash. Call it only when the person "
        "asked you to delete or remove those specific things, never on your own to free space: if they only "
        "asked what takes up space, tell them and ask what they want removed. Give full paths that the tools "
        "gave you or the person wrote, in one call. The person sees the list and decides; if they do not "
        "allow it, do not ask again. Afterwards say in one or two sentences what was moved and what was "
        "not, as the tool reports it.\n");
}

ToolActivity TrashTool::writing() const {
    return {tr("Preparing what to move to the recycle bin…"), QStringLiteral("disk")};
}

ToolActivity TrashTool::running(const ToolCall&) const {
    return {tr("Measuring what would go to the recycle bin…"), QStringLiteral("disk")};
}

ToolActivity TrashTool::afterwards() const {
    return {tr("Writing the answer…"), QStringLiteral("disk")};
}

QString TrashTool::unavailable() const {
    return QStringLiteral("Error: nothing can be sent to the recycle bin in this conversation: the person has not "
                          "turned that tool on. Tell them what you would remove and let them do it.");
}

void TrashTool::run(const ToolCall& call, const ToolContext&) {
    cancel();
    const quint64 run = m_run;
    // Las rutas: una lista, o una sola como texto.
    QStringList paths;
    const QJsonValue given = call.arguments.value(QLatin1String("paths"));
    if (given.isArray()) {
        for (const QJsonValue& path : given.toArray())
            paths.append(path.toString().trimmed());
    } else if (given.isString()) {
        paths.append(given.toString().trimmed());
    } else if (call.arguments.value(QLatin1String("path")).isString()) {
        paths.append(call.arguments.value(QLatin1String("path")).toString().trimmed());
    }
    paths.removeAll(QString());
    paths.removeDuplicates();
    if (paths.isEmpty()) {
        emit finished(failure(call, QStringLiteral("Error: paths is missing. Give the full paths of the files or "
                                                   "folders to send to the recycle bin.")));
        return;
    }
    if (paths.size() > kMaxPaths) {
        emit finished(failure(call, QStringLiteral("Error: that is %1 things at once and the limit is %2. Send a "
                                                   "folder instead of its files one by one, or fewer things.")
                                        .arg(paths.size()).arg(kMaxPaths)));
        return;
    }
    // Si alguna no vale, no se pregunta por ninguna: la lista que ve la
    // persona es la que se mandaría entera.
    QStringList refused;
    for (QString& path : paths) {
        const QString why = refusal(path);
        if (!why.isEmpty())
            refused.append(QStringLiteral("%1: %2").arg(native(clean(path)), why));
        path = clean(path);
    }
    if (!refused.isEmpty()) {
        emit finished(failure(call, QStringLiteral("Error: nothing was moved, because these cannot be sent to the "
                                                   "recycle bin:\n%1\nLeave them out or tell the person.")
                                        .arg(refused.join(QLatin1Char('\n')))));
        return;
    }
    m_call = call;
    m_paths = paths;
    // Lo que pesa cada cosa, para que la persona decida viéndolo.
    Budget budget;
    budget.stop = m_stop = std::make_shared<std::atomic_bool>(false);
    budget.ms = kMeasureMs;
    m_pool.start([this, run, paths, budget]() mutable {
        budget.clock.start();
        ToolPermission ask;
        qint64 total = 0;
        bool complete = true;
        for (const QString& path : paths) {
            const QFileInfo info(path);
            const bool folder = info.isDir() && !info.isSymLink();
            qint64 bytes = 0, files = 0;
            bool whole = true;
            if (folder) {
                whole = walk(toFs(path), budget, [&](const fs::path&, const fs::directory_entry& file) {
                    bytes += sizeOf(file);
                    ++files;
                });
            } else {
                bytes = info.size();
            }
            complete = complete && whole;
            total += bytes;
            ask.items.append(QVariantMap{{QStringLiteral("path"), native(path)},
                                         {QStringLiteral("folder"), folder},
                                         {QStringLiteral("files"), files},
                                         {QStringLiteral("size"), (whole ? QString() : QStringLiteral("≥ ")) + sizeText(bytes)}});
        }
        ask.total = (complete ? QString() : QStringLiteral("≥ ")) + sizeText(total);
        QMetaObject::invokeMethod(this, [this, run, ask] {
            if (run != m_run)
                return;
            m_waiting = true;
            emit permissionNeeded(ask);
        }, Qt::QueuedConnection);
    });
}

void TrashTool::permit(bool allowed) {
    if (!m_waiting)
        return;
    m_waiting = false;
    const ToolCall call = m_call;
    if (!allowed) {
        ToolResult result = resultFor(call);
        result.declined = true;
        result.text = QStringLiteral("Nothing was moved: the person did not allow it. Do not ask again; tell them "
                                     "briefly that nothing was removed.");
        emit finished(result);
        return;
    }
    const quint64 run = m_run;
    const QStringList paths = m_paths;
    const Mover mover = m_mover;
    emit activity({tr("Moving to the recycle bin…"), QStringLiteral("disk")});
    m_pool.start([this, run, call, paths, mover] {
        QStringList moved, failed;
        for (const QString& path : paths) {
            QString why;
            if (mover(path, &why))
                moved.append(native(path));
            else
                failed.append(QStringLiteral("%1: %2").arg(native(path), why.isEmpty() ? QStringLiteral("it could not be moved") : why));
        }
        ToolResult result = resultFor(call);
        result.failed = moved.isEmpty();
        if (!moved.isEmpty())
            result.text = QStringLiteral("Moved to the recycle bin (%1):\n%2\n").arg(moved.size()).arg(moved.join(QLatin1Char('\n')));
        if (!failed.isEmpty())
            result.text += QStringLiteral("Could not be moved (%1), they are still where they were:\n%2\n")
                               .arg(failed.size()).arg(failed.join(QLatin1Char('\n')));
        result.text = result.text.trimmed();
        // Lo ya empezado se acaba aunque se pare el turno; entonces el
        // resultado ya no tiene a quién ir.
        QMetaObject::invokeMethod(this, [this, run, result] {
            if (run == m_run)
                emit finished(result);
        }, Qt::QueuedConnection);
    });
}

void TrashTool::cancel() {
    ++m_run;
    m_waiting = false;
    if (m_stop)
        m_stop->store(true);
}

}
