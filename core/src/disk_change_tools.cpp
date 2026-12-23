#include "hexcore/disk_change_tools.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QStorageInfo>
#include <QVariantMap>

#include "disk_walk.hpp"
#include "hexcore/trash_tool.hpp"

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

namespace hexcore {

using namespace detail;

namespace {

const int kMaxPaths = 40;
const int kMeasureMs = 20000;
const qint64 kChunk = 8 * 1024 * 1024;

QJsonObject function(const char* name, const QString& description, const QJsonObject& properties,
                     const QJsonArray& required) {
    return {{QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"),
             QJsonObject{{QStringLiteral("name"), QLatin1String(name)},
                         {QStringLiteral("description"), description},
                         {QStringLiteral("parameters"),
                          QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                      {QStringLiteral("properties"), properties},
                                      {QStringLiteral("required"), required}}}}}};
}

QJsonObject text(const QString& description) {
    return {{QStringLiteral("type"), QStringLiteral("string")}, {QStringLiteral("description"), description}};
}

QString clean(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(path.trimmed()));
}

bool same(const QString& a, const QString& b) {
#ifdef Q_OS_WIN
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

// El disco de una ruta, exista ya o no: el de lo más cercano que exista.
QString volumeOf(QString path) {
    while (!QFileInfo::exists(path)) {
        const QString up = QFileInfo(path).absolutePath();
        if (up == path)
            break;
        path = up;
    }
    return QStorageInfo(path).rootPath();
}

// Lo que mide una cosa, con todo lo que tenga dentro. `whole` queda en falso
// si no dio tiempo a verlo todo: lo medido es entonces un mínimo.
qint64 measure(const QString& path, Budget& budget, qint64* files, bool* whole) {
    const QFileInfo info(path);
    if (!info.isDir() || info.isSymLink())
        return info.size();
    qint64 bytes = 0;
    *whole = walk(toFs(path), budget, [&](const fs::path&, const fs::directory_entry& file) {
        bytes += sizeOf(file);
        ++*files;
    });
    return bytes;
}

// Lo que se va copiando, para decir por dónde va y poder dejarlo.
struct Copying {
    std::shared_ptr<std::atomic_bool> stop;
    std::function<void(qint64)> tick;
    qint64 done = 0;
    QElapsedTimer clock;
    qint64 last = 0;
};

// Copia un fichero a trozos, para poder parar a medias y decir cuánto lleva.
bool copyFile(const fs::path& from, const fs::path& to, Copying& copying, QString* why) {
    QFile in(fromFs(from)), out(fromFs(to));
    if (!in.open(QIODevice::ReadOnly)) {
        *why = in.errorString();
        return false;
    }
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        *why = out.errorString();
        return false;
    }
    for (;;) {
        if (copying.stop->load()) {
            *why = QStringLiteral("it was stopped");
            return false;
        }
        const QByteArray chunk = in.read(kChunk);
        if (chunk.isEmpty())
            break;
        if (out.write(chunk) != chunk.size()) {
            *why = out.errorString();
            return false;
        }
        copying.done += chunk.size();
        if (copying.clock.elapsed() - copying.last > kTickMs) {
            copying.last = copying.clock.elapsed();
            copying.tick(copying.done);
        }
    }
    if (in.error() != QFile::NoError) {
        *why = in.errorString();
        return false;
    }
    out.close();
    // Con su fecha, como al mover de verdad.
    std::error_code ignored;
    fs::last_write_time(to, fs::last_write_time(from, ignored), ignored);
    return true;
}

// Copia `from` en `to` (que no existe), con todo lo de dentro. Los enlaces se
// copian como enlaces, sin seguirlos.
bool copyTree(const fs::path& from, const fs::path& to, Copying& copying, QString* why) {
    std::error_code error;
    const fs::file_status status = fs::symlink_status(from, error);
    if (!error && fs::is_directory(status)) {
        fs::create_directory(to, error);
        std::vector<fs::path> inside;
        for (fs::directory_iterator it(from, error), end; !error && it != end; it.increment(error))
            inside.push_back(it->path());
        if (!error) {
            for (const fs::path& child : inside)
                if (!copyTree(child, to / child.filename(), copying, why))
                    return false;
            return true;
        }
    } else if (!error && fs::is_regular_file(status)) {
        return copyFile(from, to, copying, why);
    } else if (!error) {
        fs::copy_symlink(from, to, error);
        if (!error)
            return true;
    }
    *why = QStringLiteral("%1: %2").arg(native(fromFs(from)), QString::fromLocal8Bit(error.message().c_str()).trimmed());
    return false;
}

QStringList pathsOf(const QJsonObject& arguments) {
    QStringList paths;
    const QJsonValue given = arguments.value(QLatin1String("paths"));
    if (given.isArray()) {
        for (const QJsonValue& path : given.toArray())
            paths.append(path.toString().trimmed());
    } else if (given.isString()) {
        paths.append(given.toString().trimmed());
    }
    paths.removeAll(QString());
    paths.removeDuplicates();
    return paths;
}

}

// ---- Vaciar la papelera ----

BinEmptier::BinEmptier(QObject* parent) : ConfirmedTool(parent) {
#ifdef Q_OS_WIN
    m_bins = [] {
        QList<Bin> bins;
        for (const QStorageInfo& volume : QStorageInfo::mountedVolumes()) {
            if (!volume.isValid() || !volume.isReady() || volume.bytesTotal() <= 0)
                continue;
            const TrashTool::Bin bin = TrashTool::systemBin(volume.rootPath());
            if (bin.used > 0)
                bins.append({volume.rootPath(), bin.used});
        }
        return bins;
    };
    m_emptier = [](const QString& root, QString* why) {
        const QString disk = QDir::toNativeSeparators(root);
        const HRESULT result = SHEmptyRecycleBinW(nullptr, reinterpret_cast<const wchar_t*>(disk.utf16()),
                                                  SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND);
        if (SUCCEEDED(result))
            return true;
        *why = QStringLiteral("Windows refused (0x%1)").arg(quint32(result), 8, 16, QLatin1Char('0'));
        return false;
    };
#endif
}

ToolInfo BinEmptier::info() const {
    // De la entrada de la papelera (TrashTool): se enciende con ella.
    return {QStringLiteral("trash"), tr("Empty the recycle bin"),
            tr("Empties the recycle bin, which is what frees the space of what was sent to it. It shows you how "
               "much there is first and does nothing until you accept."),
            true, QStringLiteral("disk_explore"), QStringLiteral("trash-2")};
}

QJsonArray BinEmptier::declarations() const {
    return {function("empty_recycle_bin",
                     QStringLiteral("Empties the recycle bin: what is in it is deleted for good, and its space is "
                                    "freed. "
                                    "When you call it, the app asks the person for permission and tells you whether they gave it: "
                                    "call it directly, without asking them yourself first."),
                     {{QStringLiteral("drive"),
                       text(QStringLiteral("Only this drive's recycle bin, for example C:. All of them if not given."))}},
                     {})};
}

QString BinEmptier::instructions() const {
    return QStringLiteral(
        "You can empty the recycle bin with empty_recycle_bin. What is in it is deleted for good, and that is "
        "what frees its space. Call it only when the person asks to empty it, never on your own. When they "
        "asked to free space you may tell them how much it holds.\n");
}

ToolActivity BinEmptier::writing() const {
    return {tr("Looking at the recycle bin…"), QStringLiteral("disk")};
}

ToolActivity BinEmptier::running(const ToolCall&) const {
    return writing();
}

ToolActivity BinEmptier::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("disk")};
}

QString BinEmptier::unavailable() const {
    return QStringLiteral("Error: the recycle bin cannot be emptied in this conversation: the person has not turned "
                          "that on. Tell them how much it holds and let them empty it.");
}

bool BinEmptier::prepare(const ToolCall& call, const Work&, ToolPermission* ask, QString* error) {
    if (!m_bins || !m_emptier) {
        *error = QStringLiteral("Error: emptying the recycle bin is not supported on this system yet. Tell the person "
                                "to empty it themselves.");
        return false;
    }
    const QString drive = call.arguments.value(QLatin1String("drive")).toString().trimmed().left(2);
    m_asked.clear();
    qint64 total = 0;
    for (const Bin& bin : m_bins()) {
        if (!drive.isEmpty() && !QDir::toNativeSeparators(bin.root).startsWith(drive, Qt::CaseInsensitive))
            continue;
        m_asked.append(bin);
        total += bin.used;
        ask->items.append(QVariantMap{{QStringLiteral("path"), tr("Recycle bin of %1").arg(native(bin.root))},
                                      {QStringLiteral("size"), sizeText(bin.used)},
                                      {QStringLiteral("folder"), false},
                                      {QStringLiteral("files"), 0}});
    }
    if (m_asked.isEmpty()) {
        *error = QStringLiteral("The recycle bin is already empty: there is nothing to free there.");
        return false;
    }
    ask->permanent = true;
    ask->total = sizeText(total);
    ask->title = tr("Empty the recycle bin?");
    ask->text = tr("The agent wants to empty the recycle bin. Everything in it is deleted for good and cannot be "
                   "restored.");
    ask->accept = tr("Empty it");
    ask->decline = tr("Do not empty it");
    return true;
}

QString BinEmptier::perform(const ToolCall&, const Work& work, bool* failed) {
    work.say(tr("Emptying the recycle bin…"));
    QStringList done, not_done;
    for (const Bin& bin : std::as_const(m_asked)) {
        QString why;
        if (m_emptier(bin.root, &why))
            done.append(QStringLiteral("Emptied the recycle bin of %1: %2 freed.").arg(native(bin.root), sizeText(bin.used)));
        else
            not_done.append(QStringLiteral("The recycle bin of %1 could not be emptied: %2.").arg(native(bin.root), why));
    }
    *failed = done.isEmpty();
    return (done + not_done).join(QLatin1Char('\n'));
}

// ---- Mover y crear carpetas ----

ItemMover::ItemMover(QObject* parent) : ConfirmedTool(parent) {}

ToolInfo ItemMover::info() const {
    return {QStringLiteral("move"), tr("Move and create folders"),
            tr("Moves the files and folders you approve to another folder, on this or another drive, and creates "
               "folders. It never overwrites anything, and asks you first."),
            true, QStringLiteral("disk_explore"), QStringLiteral("external-link")};
}

QJsonArray ItemMover::declarations() const {
    return {function("move_items",
                     QStringLiteral("Moves files or folders into another folder. Nothing is overwritten. "
                                    "When you call it, the app asks the person for permission and tells you whether they gave it: "
                                    "call it directly, without asking them yourself first."),
                     {{QStringLiteral("paths"),
                       QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                   {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                                   {QStringLiteral("description"), QStringLiteral("Full paths of the files or folders to move.")}}},
                      {QStringLiteral("to"),
                       text(QStringLiteral("Full path of the folder to move them into. It is created if it does not exist."))}},
                     {QStringLiteral("paths"), QStringLiteral("to")}),
            function("create_folder", QStringLiteral("Creates an empty folder. "
                                    "When you call it, the app asks the person for permission and tells you whether they gave it: "
                                    "call it directly, without asking them yourself first."),
                     {{QStringLiteral("path"), text(QStringLiteral("Full path of the new folder."))}},
                     {QStringLiteral("path")})};
}

QString ItemMover::instructions() const {
    return QStringLiteral(
        "You can move files and folders into another folder with move_items, and create a folder with "
        "create_folder. Call them only when the person asked for that. move_items takes everything in one call "
        "and creates the destination folder itself, so do not call create_folder first. Nothing is ever "
        "overwritten. Moving to another drive copies everything first and can take minutes; it frees the space "
        "on the drive it leaves. Afterwards say in one or two sentences what was moved and what was not, as "
        "the tool reports it.\n");
}

ToolActivity ItemMover::writing() const {
    return {tr("Preparing what to move…"), QStringLiteral("disk")};
}

ToolActivity ItemMover::running(const ToolCall&) const {
    return {tr("Measuring what would be moved…"), QStringLiteral("disk")};
}

ToolActivity ItemMover::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("disk")};
}

QString ItemMover::unavailable() const {
    return QStringLiteral("Error: nothing can be moved or created in this conversation: the person has not turned "
                          "that on. Tell them what you would move and let them do it.");
}

bool ItemMover::prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) {
    if (call.name == QLatin1String("create_folder")) {
        const QString path = clean(call.arguments.value(QLatin1String("path")).toString());
        if (path.isEmpty() || !QFileInfo(path).isAbsolute()) {
            *error = QStringLiteral("Error: path must be the full path of the new folder.");
            return false;
        }
        if (QFileInfo::exists(path)) {
            *error = QStringLiteral("Error: %1 already exists.").arg(native(path));
            return false;
        }
        if (TrashTool::landsInSystem(path)) {
            *error = QStringLiteral("Error: %1 is inside the operating system's folders; nothing is created there.").arg(native(path));
            return false;
        }
        m_to = path;
        ask->items.append(QVariantMap{{QStringLiteral("path"), native(path)}, {QStringLiteral("size"), QString()},
                                      {QStringLiteral("folder"), true}, {QStringLiteral("files"), 0}});
        ask->title = tr("Create this folder?");
        ask->text = tr("The agent wants to create this folder.");
        ask->accept = tr("Create it");
        ask->decline = tr("Do not create it");
        return true;
    }

    const QStringList given = pathsOf(call.arguments);
    const QString to = clean(call.arguments.value(QLatin1String("to")).toString());
    if (given.isEmpty() || to.isEmpty() || !QFileInfo(to).isAbsolute()) {
        *error = QStringLiteral("Error: give paths (the full paths of what to move) and to (the full path of the "
                                "folder to move them into).");
        return false;
    }
    if (given.size() > kMaxPaths) {
        *error = QStringLiteral("Error: that is %1 things at once and the limit is %2. Move a folder instead of its "
                                "files one by one, or fewer things.").arg(given.size()).arg(kMaxPaths);
        return false;
    }
    const QFileInfo target(to);
    if (target.exists() && !target.isDir()) {
        *error = QStringLiteral("Error: %1 is a file, not a folder.").arg(native(to));
        return false;
    }
    if (TrashTool::landsInSystem(to)) {
        *error = QStringLiteral("Error: %1 is inside the operating system's folders; nothing is moved there.").arg(native(to));
        return false;
    }
    // Si algo no vale, no se pregunta por nada: la lista que ve la persona es
    // la que se movería entera.
    QStringList paths, refused;
    for (const QString& one : given) {
        const QString path = clean(one);
        const QString name = QFileInfo(path).fileName();
        QString why = TrashTool::refusal(path);
        if (why.isEmpty() && (same(to, path) || same(to.left(path.size() + 1), path + QLatin1Char('/'))))
            why = QStringLiteral("the destination is inside it");
        if (why.isEmpty() && same(QFileInfo(path).absolutePath(), to))
            why = QStringLiteral("it is already in that folder");
        if (why.isEmpty() && (QFileInfo::exists(to + QLatin1Char('/') + name) || QFileInfo(to + QLatin1Char('/') + name).isSymLink()))
            why = QStringLiteral("the destination already has something called %1, and nothing is overwritten").arg(name);
        if (!why.isEmpty())
            refused.append(QStringLiteral("%1: %2").arg(native(path), why));
        paths.append(path);
    }
    if (!refused.isEmpty()) {
        *error = QStringLiteral("Error: nothing was moved, because these cannot be moved to %1:\n%2\nLeave them out, "
                                "choose another folder or tell the person.").arg(native(to), refused.join(QLatin1Char('\n')));
        return false;
    }
    // Lo que pesa cada cosa y, si va a otro disco, si cabe.
    Budget budget;
    budget.stop = work.stop;
    budget.ms = kMeasureMs;
    budget.clock.start();
    const QString volume = volumeOf(to);
    qint64 total = 0, across = 0;
    bool complete = true;
    for (const QString& path : std::as_const(paths)) {
        qint64 files = 0;
        bool whole = true;
        const qint64 bytes = measure(path, budget, &files, &whole);
        complete = complete && whole;
        const bool folder = QFileInfo(path).isDir() && !QFileInfo(path).isSymLink();
        total += bytes;
        if (m_alwaysCopy || !same(volumeOf(path), volume))
            across += bytes;
        ask->items.append(QVariantMap{{QStringLiteral("path"), native(path)},
                                      {QStringLiteral("size"), (whole ? QString() : QStringLiteral("≥ ")) + sizeText(bytes)},
                                      {QStringLiteral("folder"), folder}, {QStringLiteral("files"), files}});
    }
    // Sin tiempo para medirlo todo, lo medido es un mínimo: si ni eso cabe, no
    // cabe; si cabe, la copia se para sola cuando el disco se llene.
    const qint64 room = QStorageInfo(volume).bytesAvailable();
    if (across > 0 && across > room) {
        *error = QStringLiteral("Error: nothing was moved, because it does not fit: it takes %1 and %2 has %3 free. "
                                "Move less, or to another drive.").arg(sizeText(across), native(volume), sizeText(room));
        return false;
    }
    m_paths = paths;
    m_to = to;
    m_bytes = across;
    ask->total = (complete ? QString() : QStringLiteral("≥ ")) + sizeText(total);
    ask->title = tr("Move this?");
    ask->text = (target.exists() ? tr("The agent wants to move this to %1. Nothing there is overwritten.")
                                 : tr("The agent wants to move this to %1, a folder that will be created."))
                    .arg(native(to)) +
                (across > 0 ? QLatin1Char(' ') + tr("It goes to another drive, so it is copied first: it can take a while.")
                            : QString());
    ask->accept = tr("Move");
    ask->decline = tr("Do not move anything");
    return true;
}

QString ItemMover::perform(const ToolCall& call, const Work& work, bool* failed) {
    if (call.name == QLatin1String("create_folder")) {
        if (QDir().mkpath(m_to))
            return QStringLiteral("Created the folder %1.").arg(native(m_to));
        *failed = true;
        return QStringLiteral("Error: the folder %1 could not be created.").arg(native(m_to));
    }
    work.say(tr("Moving…"));
    if (!QDir().mkpath(m_to)) {
        *failed = true;
        return QStringLiteral("Error: nothing was moved: the folder %1 could not be created.").arg(native(m_to));
    }
    Copying copying;
    copying.stop = work.stop;
    copying.clock.start();
    const qint64 all = m_bytes;
    copying.tick = [&work, all](qint64 done) { work.say(tr("Moving… %1 of %2").arg(sizeText(done), sizeText(all))); };
    QStringList moved, kept;
    for (const QString& path : std::as_const(m_paths)) {
        const fs::path from = toFs(path);
        const fs::path to = toFs(m_to) / from.filename();
        QString why;
        std::error_code error;
        if (work.stop->load()) {
            why = QStringLiteral("it was stopped before its turn");
        } else if (fs::exists(fs::symlink_status(to, error))) {
            why = QStringLiteral("the destination already has something with that name");
        } else {
            // En el mismo disco es cambiar de sitio; a otro, copiar y, solo
            // con la copia entera, quitar el original.
            const bool across = m_alwaysCopy || !same(volumeOf(path), volumeOf(m_to));
            if (m_alwaysCopy)
                error = std::make_error_code(std::errc::cross_device_link);
            else
                fs::rename(from, to, error);
            if (error && across) {
                if (copyTree(from, to, copying, &why)) {
                    int left = 0;
                    QString first;
                    removeTree(from, &left, &first);
                    if (left > 0)
                        why = QStringLiteral("it was copied whole to the destination, but %1 things of the original "
                                             "could not be removed (the first one %2), so part of it is in both places")
                                  .arg(left).arg(native(first));
                } else {
                    // A medias no se deja nada en el destino.
                    int left = 0;
                    QString first;
                    removeTree(to, &left, &first);
                }
            } else if (error) {
                why = QString::fromLocal8Bit(error.message().c_str()).trimmed();
            }
        }
        if (why.isEmpty())
            moved.append(native(fromFs(to)));
        else
            kept.append(QStringLiteral("%1: %2").arg(native(path), why));
    }
    *failed = moved.isEmpty();
    QString result;
    if (!moved.isEmpty())
        result = QStringLiteral("Moved (%1), now at:\n%2\n").arg(moved.size()).arg(moved.join(QLatin1Char('\n')));
    if (!kept.isEmpty())
        result += QStringLiteral("Not moved (%1), still where they were:\n%2\n").arg(kept.size()).arg(kept.join(QLatin1Char('\n')));
    return result.trimmed();
}

}
