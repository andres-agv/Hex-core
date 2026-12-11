#include "hexcore/disk_tools.hpp"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <unordered_map>
#include <vector>

namespace hexcore {

namespace {

// Filas que se le devuelven al modelo: con más, una tabla deja de ser legible
// para un modelo pequeño y se come el contexto.
const int kMaxFolderRows = 25;
const int kMaxFileRows = 40;
const int kMaxDeepRows = 15;

QString native(const QString& path) {
    return QDir::toNativeSeparators(path);
}

// «1.4 GB», siempre con punto: lo lee el modelo, no la persona.
QString sizeText(qint64 bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = double(bytes);
    int unit = 0;
    while (value >= 1024 && unit < 4) {
        value /= 1024;
        ++unit;
    }
    return unit == 0 ? QStringLiteral("%1 B").arg(bytes)
                     : QStringLiteral("%1 %2").arg(QString::number(value, 'f', 1), QLatin1String(units[unit]));
}

namespace fs = std::filesystem;

fs::path toFs(const QString& path) {
    return fs::path(path.toStdU16String());
}

QString fromFs(const fs::path& path) {
    return QString::fromStdU16String(path.generic_u16string());
}

// Un recorrido con su tope: se para si se cancela o se pasa de tiempo. De vez
// en cuando dice por `tick` cuántos ficheros lleva vistos.
struct Budget {
    std::shared_ptr<std::atomic_bool> stop;
    QElapsedTimer clock;
    int ms = 0;
    std::function<void(qint64)> tick;
    qint64 seen = 0;
    qint64 lastTick = 0;
    bool spent() const { return stop->load() || clock.elapsed() > ms; }
};

// Cada cuánto se dice por dónde va.
const int kTickMs = 1500;

// Pasa por todos los ficheros de `root`, carpetas dentro de carpetas, sin
// seguir enlaces ni uniones (ni son carpeta ni fichero corriente para
// `symlink_status`). `visit` recibe la carpeta y el fichero. false si se quedó
// a medias. Con std::filesystem y no con QDirIterator: el tamaño y la fecha
// vienen ya con el listado de la carpeta, sin otra consulta por fichero.
template <typename Visit>
bool walk(const fs::path& root, Budget& budget, Visit&& visit) {
    std::vector<fs::path> pending{root};
    while (!pending.empty()) {
        if (budget.spent())
            return false;
        if (budget.tick && budget.clock.elapsed() - budget.lastTick > kTickMs) {
            budget.lastTick = budget.clock.elapsed();
            budget.tick(budget.seen);
        }
        const fs::path folder = std::move(pending.back());
        pending.pop_back();
        std::error_code error;
        fs::directory_iterator entries(folder, fs::directory_options::skip_permission_denied, error);
        for (; !error && entries != fs::directory_iterator(); entries.increment(error)) {
            std::error_code ignored;
            const fs::file_status status = entries->symlink_status(ignored);
            if (fs::is_directory(status)) {
                pending.push_back(entries->path());
            } else if (fs::is_regular_file(status)) {
                ++budget.seen;
                visit(folder, *entries);
            }
        }
    }
    return true;
}

qint64 sizeOf(const fs::directory_entry& file) {
    std::error_code ignored;
    const auto size = file.file_size(ignored);
    return ignored ? 0 : qint64(size);
}

// La carpeta que nombra el modelo, ya comprobada; vacío y `why` si no vale.
QString folderFrom(const QJsonObject& arguments, QString* why) {
    QString path = arguments.value(QLatin1String("path")).toString().trimmed();
    if (path.size() > 1 && (path.startsWith(QLatin1Char('"')) || path.startsWith(QLatin1Char('\''))))
        path = path.mid(1, path.size() - 2);
    if (path.isEmpty()) {
        *why = QStringLiteral("Error: path is missing. Give the full path of a folder; disk_overview lists the "
                              "drives and the usual folders.");
        return {};
    }
    if (path == QLatin1String("~") || path.startsWith(QLatin1String("~/")) || path.startsWith(QLatin1String("~\\")))
        path = QDir::homePath() + path.mid(1);
    // «C:» a secas es la carpeta en curso de ese disco, no su raíz.
    if (path.size() == 2 && path.at(1) == QLatin1Char(':'))
        path += QLatin1Char('/');
    const QFileInfo info(QDir::cleanPath(QDir::fromNativeSeparators(path)));
    if (!info.isAbsolute()) {
        *why = QStringLiteral("Error: %1 is not a full path. Give the full path of a folder; disk_overview lists "
                              "the drives and the usual folders.").arg(path);
        return {};
    }
    if (!info.exists() || !info.isDir()) {
        *why = QStringLiteral("Error: there is no folder %1. Use a path that a tool gave you; disk_overview "
                              "lists the drives and the usual folders.").arg(native(info.filePath()));
        return {};
    }
    return info.filePath();
}

QString overview() {
    QString text = QStringLiteral("Drives:\n");
    for (const QStorageInfo& volume : QStorageInfo::mountedVolumes()) {
        static const QStringList pseudo{QStringLiteral("tmpfs"), QStringLiteral("devtmpfs"), QStringLiteral("squashfs"),
                                        QStringLiteral("overlay"), QStringLiteral("efivarfs")};
        if (!volume.isValid() || !volume.isReady() || volume.bytesTotal() <= 0 ||
            pseudo.contains(QString::fromLatin1(volume.fileSystemType())))
            continue;
        const int free = int(volume.bytesAvailable() * 100 / volume.bytesTotal());
        text += QStringLiteral("%1  %2 total, %3 used, %4 free (%5% free)%6\n")
                    .arg(native(volume.rootPath()), sizeText(volume.bytesTotal()),
                         sizeText(volume.bytesTotal() - volume.bytesAvailable()), sizeText(volume.bytesAvailable()))
                    .arg(free)
                    .arg(volume.name().isEmpty() ? QString() : QStringLiteral("  [%1]").arg(volume.name()));
    }
    text += QStringLiteral("Usual folders:\n");
    const std::pair<const char*, QStandardPaths::StandardLocation> usual[] = {
        {"Home", QStandardPaths::HomeLocation},           {"Desktop", QStandardPaths::DesktopLocation},
        {"Documents", QStandardPaths::DocumentsLocation}, {"Downloads", QStandardPaths::DownloadLocation},
        {"Pictures", QStandardPaths::PicturesLocation},   {"Videos", QStandardPaths::MoviesLocation},
        {"Music", QStandardPaths::MusicLocation},         {"Temporary files", QStandardPaths::TempLocation},
        {"Program data", QStandardPaths::GenericDataLocation},
        {"Program caches", QStandardPaths::GenericCacheLocation}};
    for (const auto& [label, where] : usual) {
        const QString path = QStandardPaths::writableLocation(where);
        if (!path.isEmpty() && QFileInfo(path).isDir())
            text += QStringLiteral("%1: %2\n").arg(QLatin1String(label), native(path));
    }
    return text.trimmed();
}

QString folderSizes(const QString& folder, Budget& budget) {
    struct Row {
        QString name;
        qint64 bytes = 0;
        qint64 files = 0;
        bool folder = false;
        bool partial = false;
    };
    QList<Row> rows;
    // Lo que pesan los ficheros que cada carpeta tiene directamente, a
    // cualquier profundidad: dice dónde están de verdad los datos.
    std::unordered_map<fs::path::string_type, qint64> own;
    bool complete = true;
    const fs::path root = toFs(folder);
    std::error_code error;
    fs::directory_iterator entries(root, fs::directory_options::skip_permission_denied, error);
    for (; !error && entries != fs::directory_iterator(); entries.increment(error)) {
        std::error_code ignored;
        const fs::file_status status = entries->symlink_status(ignored);
        Row row;
        row.name = fromFs(entries->path().filename());
        if (fs::is_directory(status)) {
            row.folder = true;
            row.partial = !walk(entries->path(), budget, [&](const fs::path& where, const fs::directory_entry& file) {
                const qint64 size = sizeOf(file);
                row.bytes += size;
                ++row.files;
                own[where.native()] += size;
            });
            complete = complete && !row.partial;
        } else if (fs::is_regular_file(status)) {
            row.bytes = sizeOf(*entries);
            row.files = 1;
            own[root.native()] += row.bytes;
        } else {
            continue;
        }
        rows.append(row);
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.bytes > b.bytes; });
    qint64 bytes = 0, files = 0;
    for (const Row& row : std::as_const(rows)) {
        bytes += row.bytes;
        files += row.files;
    }
    QString text = QStringLiteral("Folder %1: %2%3 in %4 files.\n")
                       .arg(native(folder), complete ? QString() : QStringLiteral("at least "), sizeText(bytes))
                       .arg(files);
    if (rows.isEmpty())
        return text + QStringLiteral("It is empty.");
    text += QStringLiteral("Size | Files | Name (a name ending in a slash is a folder)\n");
    qint64 restBytes = 0;
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const Row& row = rows.at(i);
        if (i >= kMaxFolderRows) {
            restBytes += row.bytes;
            continue;
        }
        text += QStringLiteral("%1%2 | %3 | %4%5\n")
                    .arg(row.partial ? QStringLiteral("at least ") : QString(), sizeText(row.bytes))
                    .arg(row.files)
                    .arg(row.name, row.folder ? QStringLiteral("/") : QString());
    }
    if (rows.size() > kMaxFolderRows)
        text += QStringLiteral("(the %1 largest of %2; the rest add up to %3)\n")
                    .arg(kMaxFolderRows).arg(rows.size()).arg(sizeText(restBytes));
    // Las carpetas de más abajo donde están los ficheros gordos: con esto no
    // hace falta bajar una a una. Solo si hay más de un nivel que enseñar.
    std::vector<std::pair<qint64, const fs::path::string_type*>> heavy;
    for (const auto& [path, size] : own)
        if (path != root.native() && size > 0)
            heavy.emplace_back(size, &path);
    const size_t shown = std::min<size_t>(heavy.size(), kMaxDeepRows);
    std::partial_sort(heavy.begin(), heavy.begin() + shown, heavy.end(),
                      [](const auto& a, const auto& b) { return a.first > b.first; });
    // Si todas son hijas directas, ya están en la tabla de arriba.
    const auto folders = std::count_if(rows.cbegin(), rows.cend(), [](const Row& row) { return row.folder; });
    if (heavy.size() > size_t(folders)) {
        text += QStringLiteral("Folders at any depth whose own files take the most (not counting their subfolders):\n"
                               "Size | Path\n");
        for (size_t i = 0; i < shown; ++i)
            text += QStringLiteral("%1 | %2\n").arg(sizeText(heavy[i].first), native(fromFs(fs::path(*heavy[i].second))));
    }
    if (!complete)
        text += QStringLiteral("(it took too long and was stopped: the sizes marked \"at least\" are not "
                               "complete. Call folder_sizes on one of those folders to measure it alone.)\n");
    return text.trimmed();
}

QString findFiles(const QString& folder, const QJsonObject& arguments, Budget& budget) {
    const QString name = arguments.value(QLatin1String("name")).toString().trimmed();
    const double minMb = arguments.value(QLatin1String("min_size_mb")).toVariant().toDouble();
    const int days = arguments.value(QLatin1String("older_than_days")).toVariant().toInt();
    const qint64 minBytes = qint64(qMax(0.0, minMb) * 1024 * 1024);
    const QDateTime before = days > 0 ? QDateTime::currentDateTime().addDays(-days) : QDateTime();
    const bool wildcard = name.contains(QLatin1Char('*')) || name.contains(QLatin1Char('?'));
    const QRegularExpression pattern = QRegularExpression::fromWildcard(
        name, Qt::CaseInsensitive, QRegularExpression::NonPathWildcardConversion);

    struct Found {
        fs::path path;
        qint64 bytes = 0;
        QDateTime modified;
    };
    std::vector<Found> found;
    const auto bySize = [](const Found& a, const Found& b) { return a.bytes > b.bytes; };
    qint64 count = 0, bytes = 0;
    const bool complete = walk(toFs(folder), budget, [&](const fs::path&, const fs::directory_entry& file) {
        const qint64 size = sizeOf(file);
        if (size < minBytes)
            return;
        if (!name.isEmpty()) {
            const QString fileName = fromFs(file.path().filename());
            if (!(wildcard ? pattern.match(fileName).hasMatch() : fileName.contains(name, Qt::CaseInsensitive)))
                return;
        }
        std::error_code ignored;
        const auto system = std::chrono::clock_cast<std::chrono::system_clock>(file.last_write_time(ignored));
        const QDateTime modified = QDateTime::fromMSecsSinceEpoch(
            std::chrono::duration_cast<std::chrono::milliseconds>(system.time_since_epoch()).count());
        if (before.isValid() && modified >= before)
            return;
        ++count;
        bytes += size;
        found.push_back({file.path(), size, modified});
        // De los que van saliendo solo hacen falta los mayores.
        if (found.size() > size_t(kMaxFileRows) * 20) {
            std::sort(found.begin(), found.end(), bySize);
            found.resize(kMaxFileRows);
        }
    });
    std::sort(found.begin(), found.end(), bySize);
    QStringList asked;
    if (!name.isEmpty())
        asked.append(QStringLiteral("name \"%1\"").arg(name));
    if (minBytes > 0)
        asked.append(QStringLiteral("at least %1").arg(sizeText(minBytes)));
    if (days > 0)
        asked.append(QStringLiteral("not changed in %1 days").arg(days));
    QString text = QStringLiteral("%1%2 files (%3) under %4%5.\n")
                       .arg(complete ? QString() : QStringLiteral("At least "))
                       .arg(count)
                       .arg(sizeText(bytes), native(folder),
                            asked.isEmpty() ? QString() : QStringLiteral(" with ") + asked.join(QStringLiteral(", ")));
    if (count > 0) {
        if (count > kMaxFileRows)
            text += QStringLiteral("The %1 largest:\n").arg(kMaxFileRows);
        text += QStringLiteral("Size | Last changed | Path\n");
        for (size_t i = 0; i < found.size() && i < size_t(kMaxFileRows); ++i)
            text += QStringLiteral("%1 | %2 | %3\n")
                        .arg(sizeText(found[i].bytes), found[i].modified.toString(QStringLiteral("yyyy-MM-dd")),
                             native(fromFs(found[i].path)));
    }
    if (!complete)
        text += QStringLiteral("(it took too long and was stopped before looking everywhere: search a smaller "
                               "folder to be sure.)\n");
    return text.trimmed();
}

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

QJsonObject parameter(const char* type, const QString& description) {
    return {{QStringLiteral("type"), QLatin1String(type)}, {QStringLiteral("description"), description}};
}

}

DiskExplorer::DiskExplorer(QObject* parent) : ChatTool(parent) {
    m_pool.setMaxThreadCount(1);
}

DiskExplorer::~DiskExplorer() {
    cancel();
    m_pool.waitForDone();
}

ToolInfo DiskExplorer::info() const {
    return {QStringLiteral("disk_explore"), tr("Explore the disk"),
            tr("Sees the drives, what takes up space in a folder and finds files by name, size or age. "
               "It only reads names and sizes."),
            false};
}

QJsonArray DiskExplorer::declarations() const {
    const QJsonObject path = parameter("string", QStringLiteral("Full path of the folder."));
    return {
        function("disk_overview",
                 QStringLiteral("Lists this computer's drives with their total and free space, and the full paths "
                                "of the usual folders (home, downloads, documents, temporary files, program data)."),
                 {}, {}),
        function("folder_sizes",
                 QStringLiteral("Measures what is directly inside a folder: each subfolder (with everything in it) "
                                "and each file, largest first."),
                 {{QStringLiteral("path"), path}}, {QStringLiteral("path")}),
        function("find_files",
                 QStringLiteral("Finds files anywhere inside a folder, largest first. All the filters are optional; "
                                "with none it gives the largest files."),
                 {{QStringLiteral("path"), path},
                  {QStringLiteral("name"),
                   parameter("string", QStringLiteral("Part of the file name, or a pattern with * such as *.iso."))},
                  {QStringLiteral("min_size_mb"),
                   parameter("number", QStringLiteral("Only files of at least this many megabytes."))},
                  {QStringLiteral("older_than_days"),
                   parameter("integer", QStringLiteral("Only files not changed in this many days."))}},
                 {QStringLiteral("path")})};
}

QString DiskExplorer::instructions() const {
    return QStringLiteral(
        "You can look at this computer's disk: disk_overview (the drives, their free space and the usual "
        "folders), folder_sizes (what takes up space inside a folder) and find_files (files by name, size or "
        "age). They only read names, sizes and dates: they never open, change or delete anything. When you do "
        "not know the paths, start with disk_overview. To find what fills a drive, call folder_sizes on the "
        "root of the drive itself (for example C:\\): it measures everything on it, which can take a few "
        "minutes, and also lists the folders at any depth that hold the largest files. The usual folders are "
        "only a small part of a drive, so do not stop at them. Then go down with folder_sizes or find_files "
        "into whatever is largest. Before answering, add up what you found and compare it with the space used "
        "on the drive: if it explains only a small part, keep looking, and never present a small folder as a "
        "cause. Use only paths that the tools gave you or the person wrote, and report the sizes as the tools "
        "give them. When you report several folders or files, put them in a Markdown table (what it is, "
        "size, full path), largest first, and keep the text around it short.\n");
}

ToolActivity DiskExplorer::writing() const {
    return {tr("Looking at the disk…"), QStringLiteral("disk")};
}

ToolActivity DiskExplorer::running(const ToolCall& call) const {
    const QString path = native(call.arguments.value(QLatin1String("path")).toString().trimmed());
    if (call.name == QLatin1String("folder_sizes") && !path.isEmpty())
        return {tr("Measuring %1…").arg(path), QStringLiteral("disk")};
    if (call.name == QLatin1String("find_files") && !path.isEmpty())
        return {tr("Searching in %1…").arg(path), QStringLiteral("disk")};
    return writing();
}

ToolActivity DiskExplorer::afterwards() const {
    return {tr("Reading what was found…"), QStringLiteral("disk")};
}

QString DiskExplorer::unavailable() const {
    return QStringLiteral("Error: the disk tools are not available in this conversation. Answer without them.");
}

void DiskExplorer::run(const ToolCall& call, const ToolContext& context) {
    cancel();
    const quint64 run = m_run;
    Budget budget;
    budget.stop = m_stop = std::make_shared<std::atomic_bool>(false);
    budget.ms = m_budgetMs;
    const int room = context.room;
    // Mientras recorre, dice cuántos ficheros lleva: un disco entero son minutos.
    const QString where = native(call.arguments.value(QLatin1String("path")).toString().trimmed());
    budget.tick = [this, run, where](qint64 seen) {
        const ToolActivity going{tr("Looking in %1… %L2 files").arg(where).arg(seen), QStringLiteral("disk")};
        QMetaObject::invokeMethod(this, [this, run, going] {
            if (run == m_run)
                emit activity(going);
        }, Qt::QueuedConnection);
    };
    m_pool.start([this, run, call, budget, room]() mutable {
        budget.clock.start();
        ToolResult result = resultFor(call);
        QString why;
        if (call.name == QLatin1String("disk_overview")) {
            result.text = overview();
        } else {
            const QString folder = folderFrom(call.arguments, &why);
            if (folder.isEmpty()) {
                result.text = why;
                result.failed = true;
            } else {
                result.text = call.name == QLatin1String("find_files") ? findFiles(folder, call.arguments, budget)
                                                                       : folderSizes(folder, budget);
            }
        }
        // Lo que no quepa en la conversación se corta por filas enteras.
        if (room > 0 && result.text.size() > room) {
            result.text = result.text.left(result.text.lastIndexOf(QLatin1Char('\n'), room)) +
                          QStringLiteral("\n(cut here: the rest did not fit in the conversation)");
        }
        QMetaObject::invokeMethod(this, [this, run, result] {
            if (run == m_run)
                emit finished(result);
        }, Qt::QueuedConnection);
    });
}

void DiskExplorer::cancel() {
    ++m_run;
    if (m_stop)
        m_stop->store(true);
}

}
