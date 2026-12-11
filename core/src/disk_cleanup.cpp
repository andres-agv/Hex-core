#include "disk_cleanup.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>
#include <chrono>
#include <map>
#include <unordered_map>

#include "hexcore/trash_tool.hpp"

namespace hexcore::detail {

namespace {

const int kMaxGroups = 12;
const int kMaxCopies = 5;
// Lo que ocupa menos que esto no merece una fila.
const qint64 kWorthListing = 10 * 1024 * 1024;
// Lo que se lee de cada punta y del medio para descartar pronto.
const qint64 kSample = 64 * 1024;
const qint64 kChunk = 4 * 1024 * 1024;

QString changed(const fs::path& path) {
    std::error_code error;
    const auto system = std::chrono::clock_cast<std::chrono::system_clock>(fs::last_write_time(path, error));
    if (error)
        return QStringLiteral("?");
    return QDateTime::fromMSecsSinceEpoch(
               std::chrono::duration_cast<std::chrono::milliseconds>(system.time_since_epoch()).count())
        .toString(QStringLiteral("yyyy-MM-dd"));
}

// Una huella de tres trozos del fichero: el principio, el medio y el final.
// Vacía si no se pudo leer.
QByteArray sample(const fs::path& path, qint64 bytes) {
    QFile file(fromFs(path));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (const qint64 at : {qint64(0), qMax<qint64>(0, bytes / 2 - kSample / 2), qMax<qint64>(0, bytes - kSample)}) {
        if (!file.seek(at))
            return {};
        hash.addData(file.read(kSample));
    }
    return hash.result();
}

enum class Same { Yes, No, Unknown };

// Byte a byte. Unknown si se acabó el tiempo o no se pudo leer.
Same compare(const fs::path& a, const fs::path& b, Budget& budget) {
    QFile first(fromFs(a)), second(fromFs(b));
    if (!first.open(QIODevice::ReadOnly) || !second.open(QIODevice::ReadOnly))
        return Same::Unknown;
    for (;;) {
        if (budget.spent())
            return Same::Unknown;
        const QByteArray one = first.read(kChunk);
        const QByteArray other = second.read(kChunk);
        if (one != other)
            return Same::No;
        if (one.isEmpty())
            return first.error() == QFile::NoError && second.error() == QFile::NoError ? Same::Yes : Same::Unknown;
    }
}

struct Group {
    qint64 bytes = 0;
    std::vector<fs::path> copies;
    // Comparados enteros; si no, solo el tamaño y los tres trozos.
    bool whole = true;
    qint64 extra() const { return bytes * qint64(copies.size() - 1); }
};

}

QString findDuplicates(const QString& folder, const QJsonObject& arguments, Budget& budget) {
    const QJsonValue asked = arguments.value(QLatin1String("min_size_mb"));
    const double minMb = asked.isUndefined() || asked.isNull() ? 1.0 : asked.toVariant().toDouble();
    const qint64 minBytes = qMax<qint64>(1, qint64(minMb * 1024 * 1024));

    // Solo pueden ser iguales los que miden lo mismo.
    std::unordered_map<qint64, std::vector<fs::path>> bySize;
    const bool complete = walk(toFs(folder), budget, [&](const fs::path&, const fs::directory_entry& file) {
        const qint64 size = sizeOf(file);
        if (size >= minBytes)
            bySize[size].push_back(file.path());
    });
    std::vector<std::pair<qint64, std::vector<fs::path>>> sizes;
    for (auto& [size, paths] : bySize)
        if (paths.size() > 1)
            sizes.emplace_back(size, std::move(paths));
    // Primero donde más puede sobrar, por si no da tiempo a todo.
    std::sort(sizes.begin(), sizes.end(), [](const auto& a, const auto& b) {
        return a.first * qint64(a.second.size() - 1) > b.first * qint64(b.second.size() - 1);
    });

    std::vector<Group> groups;
    bool all = true;
    for (const auto& [size, paths] : sizes) {
        if (budget.spent()) {
            all = false;
            break;
        }
        // De los que miden igual, juntos los que tienen los mismos tres trozos.
        std::map<QByteArray, std::vector<fs::path>> bySample;
        for (const fs::path& path : paths) {
            if (budget.spent())
                break;
            const QByteArray print = sample(path, size);
            if (!print.isEmpty())
                bySample[print].push_back(path);
        }
        for (auto& [print, alike] : bySample) {
            // Y de esos, por clases: cada uno contra el primero de cada clase.
            std::vector<Group> classes;
            for (const fs::path& path : alike) {
                bool placed = false;
                for (Group& known : classes) {
                    std::error_code error;
                    // Dos nombres del mismo fichero no son una copia.
                    if (fs::equivalent(known.copies.front(), path, error) && !error) {
                        placed = true;
                        break;
                    }
                    const Same same = compare(known.copies.front(), path, budget);
                    if (same == Same::No)
                        continue;
                    known.copies.push_back(path);
                    known.whole = known.whole && same == Same::Yes;
                    placed = true;
                    break;
                }
                if (!placed)
                    classes.push_back({size, {path}, true});
            }
            for (Group& found : classes)
                if (found.copies.size() > 1)
                    groups.push_back(std::move(found));
        }
    }
    std::sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.extra() > b.extra(); });

    const QString least = sizeText(minBytes);
    QString text;
    if (groups.empty()) {
        text = QStringLiteral("No identical files of at least %1 under %2.\n").arg(least, native(folder));
    } else {
        qint64 extra = 0;
        for (const Group& group : groups)
            extra += group.extra();
        text = QStringLiteral("%1 groups of identical files of at least %2 under %3. The extra copies take %4 "
                              "(keeping one of each group).\n")
                   .arg(groups.size()).arg(least, native(folder), sizeText(extra));
        for (size_t i = 0; i < groups.size() && i < size_t(kMaxGroups); ++i) {
            const Group& group = groups[i];
            text += QStringLiteral("Group %1: %2 copies of %3 each, %4 extra%5\n")
                        .arg(i + 1).arg(group.copies.size())
                        .arg(sizeText(group.bytes), sizeText(group.extra()),
                             group.whole ? QString()
                                         : QStringLiteral(" (same size and same start, middle and end, but there was "
                                                          "no time to compare them whole: say so)"));
            for (size_t c = 0; c < group.copies.size() && c < size_t(kMaxCopies); ++c)
                text += QStringLiteral("  %1 | last changed %2\n")
                            .arg(native(fromFs(group.copies[c])), changed(group.copies[c]));
            if (group.copies.size() > size_t(kMaxCopies))
                text += QStringLiteral("  … and %1 more copies\n").arg(group.copies.size() - kMaxCopies);
        }
        if (groups.size() > size_t(kMaxGroups))
            text += QStringLiteral("(%1 smaller groups not listed: ask with a larger min_size_mb or a smaller folder.)\n")
                        .arg(groups.size() - kMaxGroups);
    }
    if (!complete || !all)
        text += QStringLiteral("(it took too long and was stopped before comparing everything: there may be more. "
                               "Look in a smaller folder or with a larger min_size_mb to be sure.)\n");
    return text.trimmed();
}

namespace {

// Quién puede quitar lo de un sitio.
enum class Who { Agent, Ask, Person, System };

struct Place {
    QString what;
    QString path;
    Who who = Who::Agent;
    // La carpeta que se enseña, si se mide una de dentro (los perfiles de un
    // navegador salen juntos, en una fila).
    QString shown = {};
    // Solo los ficheros con estas terminaciones; vacío, todos.
    QStringList endings;
    qint64 bytes = 0;
    qint64 files = 0;
    bool whole = true;
};

QString home(const QString& below) {
    return QDir::homePath() + QLatin1Char('/') + below;
}

QString env(const char* name, const QString& below = {}) {
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? QString() : QDir::fromNativeSeparators(value) + below;
}

// Una carpeta por cada perfil de un navegador: `base`/<perfil>/`below`.
void profiles(std::vector<Place>& places, const QString& what, const QString& base, const QStringList& below) {
    if (base.isEmpty())
        return;
    // Lo que se enseña deja claro que es solo la caché, no el perfil: dentro
    // de esa carpeta están también las contraseñas y los marcadores.
    const QString shown = QStringLiteral("%1/<each profile>/%2 (only those folders)").arg(base, below.join(QStringLiteral(", ")));
    for (const QFileInfo& profile : QDir(base).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        for (const QString& folder : below)
            places.push_back({what, profile.filePath() + QLatin1Char('/') + folder, Who::Agent, shown});
}

std::vector<Place> usualPlaces() {
    std::vector<Place> places;
    const auto add = [&](const char* what, const QString& path, Who who = Who::Agent, const QStringList& endings = {}) {
        if (!path.isEmpty())
            places.push_back({QLatin1String(what), path, who, {}, endings});
    };
    add("Temporary files", QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    add("Installers and archives in Downloads", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
        Who::Ask, {QStringLiteral(".exe"), QStringLiteral(".msi"), QStringLiteral(".iso"), QStringLiteral(".zip"),
                   QStringLiteral(".7z"), QStringLiteral(".rar"), QStringLiteral(".dmg"), QStringLiteral(".pkg"),
                   QStringLiteral(".deb"), QStringLiteral(".rpm"), QStringLiteral(".tar.gz"), QStringLiteral(".appimage")});
    // Lo que guardan las herramientas de programar: se vuelve a bajar solo.
    add("pip cache", home(QStringLiteral(".cache/pip")));
    add("uv cache", home(QStringLiteral(".cache/uv")));
    add("Hugging Face cache (downloaded models)", home(QStringLiteral(".cache/huggingface")), Who::Ask);
    add("npm cache", home(QStringLiteral(".npm/_cacache")));
    add("Gradle cache", home(QStringLiteral(".gradle/caches")));
    add("NuGet packages", home(QStringLiteral(".nuget/packages")));
    add("Cargo registry", home(QStringLiteral(".cargo/registry")));
#if defined(Q_OS_WIN)
    const QString local = env("LOCALAPPDATA");
    const QString windows = env("SystemRoot");
    add("pip cache", env("LOCALAPPDATA", QStringLiteral("/pip/Cache")));
    add("npm cache", env("LOCALAPPDATA", QStringLiteral("/npm-cache")));
    add("uv cache", env("LOCALAPPDATA", QStringLiteral("/uv/cache")));
    add("Leftovers of program updates", env("LOCALAPPDATA", QStringLiteral("/SquirrelTemp")));
    add("Crash dumps", env("LOCALAPPDATA", QStringLiteral("/CrashDumps")));
    const QStringList caches{QStringLiteral("Cache"), QStringLiteral("Code Cache"), QStringLiteral("GPUCache")};
    profiles(places, QStringLiteral("Chrome cache"), env("LOCALAPPDATA", QStringLiteral("/Google/Chrome/User Data")), caches);
    profiles(places, QStringLiteral("Edge cache"), env("LOCALAPPDATA", QStringLiteral("/Microsoft/Edge/User Data")), caches);
    profiles(places, QStringLiteral("Brave cache"),
             env("LOCALAPPDATA", QStringLiteral("/BraveSoftware/Brave-Browser/User Data")), caches);
    profiles(places, QStringLiteral("Firefox cache"), env("LOCALAPPDATA", QStringLiteral("/Mozilla/Firefox/Profiles")),
             {QStringLiteral("cache2")});
    if (!windows.isEmpty()) {
        add("Windows temporary files", windows + QStringLiteral("/Temp"), Who::System);
        add("Windows Update downloads", windows + QStringLiteral("/SoftwareDistribution/Download"), Who::System);
        add("Windows crash dumps", windows + QStringLiteral("/Minidump"), Who::System);
    }
    Q_UNUSED(local);
#elif defined(Q_OS_MACOS)
    add("Program caches", home(QStringLiteral("Library/Caches")), Who::Ask);
    add("Trash", home(QStringLiteral(".Trash")), Who::Person);
#else
    add("Program caches", home(QStringLiteral(".cache")), Who::Ask);
    add("Trash", home(QStringLiteral(".local/share/Trash")), Who::Person);
    add("System temporary files", QStringLiteral("/var/tmp"), Who::System);
#endif
    return places;
}

QString how(Who who) {
    switch (who) {
    case Who::Agent:
        return QStringLiteral("you, with the person's permission: what is inside, not the folder itself");
    case Who::Ask:
        return QStringLiteral("you, but ask which ones first: the person may want some");
    case Who::Person:
        return QStringLiteral("the person, by emptying it");
    case Who::System:
        break;
    }
    return QStringLiteral("the person, from the system's storage settings");
}

}

QString cleanupCandidates(Budget& budget) {
    std::vector<Place> places;
    QStringList seen;
    for (Place& place : usualPlaces()) {
        const QFileInfo info(place.path);
        const QString real = info.canonicalFilePath();
        // La misma carpeta puede llegar por dos caminos (pip, en Windows).
        if (!info.isDir() || real.isEmpty() || seen.contains(real, Qt::CaseInsensitive))
            continue;
        seen.append(real);
        place.whole = walk(toFs(place.path), budget, [&](const fs::path&, const fs::directory_entry& file) {
            if (!place.endings.isEmpty()) {
                const QString name = fromFs(file.path().filename());
                if (std::none_of(place.endings.cbegin(), place.endings.cend(),
                                 [&](const QString& ending) { return name.endsWith(ending, Qt::CaseInsensitive); }))
                    return;
            }
            place.bytes += sizeOf(file);
            ++place.files;
        });
        if (place.bytes == 0)
            continue;
        // Las que se enseñan como una sola carpeta, sumadas en su fila.
        const auto same = std::find_if(places.begin(), places.end(), [&](const Place& other) {
            return !place.shown.isEmpty() && other.what == place.what && other.path == place.shown;
        });
        if (same != places.end()) {
            same->bytes += place.bytes;
            same->files += place.files;
            same->whole = same->whole && place.whole;
            continue;
        }
        if (!place.shown.isEmpty())
            place.path = place.shown;
        places.push_back(std::move(place));
    }
#ifdef Q_OS_WIN
    // La papelera de cada disco, y lo que Windows guarda en la raíz.
    for (const QStorageInfo& volume : QStorageInfo::mountedVolumes()) {
        if (!volume.isValid() || !volume.isReady() || volume.bytesTotal() <= 0)
            continue;
        const TrashTool::Bin bin = TrashTool::systemBin(volume.rootPath());
        if (bin.used > 0)
            places.push_back({QStringLiteral("Recycle bin of %1").arg(native(volume.rootPath())), {}, Who::Person, {}, {}, bin.used});
        std::error_code error;
        for (fs::directory_iterator it(toFs(volume.rootPath()), fs::directory_options::skip_permission_denied, error), end;
             !error && it != end; it.increment(error)) {
            const QString name = fromFs(it->path().filename()).toLower();
            if (name == QLatin1String("hiberfil.sys"))
                places.push_back({QStringLiteral("Hibernation file"), fromFs(it->path()), Who::System, {}, {}, sizeOf(*it), 1});
            else if (name == QLatin1String("memory.dmp"))
                places.push_back({QStringLiteral("Windows crash dump"), fromFs(it->path()), Who::System, {}, {}, sizeOf(*it), 1});
        }
    }
#endif
    std::sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.bytes > b.bytes; });
    places.erase(std::remove_if(places.begin(), places.end(), [](const Place& place) { return place.bytes < kWorthListing; }),
                 places.end());
    if (places.empty())
        return QStringLiteral("Nothing found in the usual places that can be cleaned.");
    qint64 total = 0;
    bool complete = true;
    for (const Place& place : places) {
        total += place.bytes;
        complete = complete && place.whole;
    }
    QString text = QStringLiteral("The usual places where removable things pile up take %1%2 in total, largest "
                                  "first:\nWhat | Size | Path | Who can remove it\n")
                       .arg(complete ? QString() : QStringLiteral("at least "), sizeText(total));
    for (const Place& place : places)
        text += QStringLiteral("%1 | %2%3 | %4 | %5\n")
                    .arg(place.what, place.whole ? QString() : QStringLiteral("at least "), sizeText(place.bytes),
                         place.path.isEmpty() ? QStringLiteral("-") : native(place.path), how(place.who));
    text += QStringLiteral("Caches and temporary files are made again when needed. Programs that are open keep some of these files in use, so not all of it can go. These "
                           "are only the usual places: what fills a drive is often somewhere else (folder_sizes). When you show "
                           "this to the person, keep the last column in the table, in a few words of their language: "
                           "whether it can simply go, has to be looked at first because they may want some of it, is "
                           "theirs to empty, or is removed from the system's settings. Do not sum that up in a note "
                           "instead.");
    return text;
}

}
