#include "project_files.hpp"

#include <QDir>
#include <QFileInfo>
#include <QMap>

#include <algorithm>

#include "desk_intake.hpp"

namespace hexcore::detail {

namespace {

// Una carpeta con más ficheros que estos no es un proyecto.
const int kMostSeen = 20000;

}

bool builtFolder(const QString& path) {
    for (const char* mark : {"CMakeCache.txt", "CACHEDIR.TAG", "pyvenv.cfg"})
        if (QFileInfo::exists(path + QLatin1Char('/') + QLatin1String(mark)))
            return true;
    return false;
}

ProjectFiles projectFiles(const QString& root, const std::atomic_bool* stop) {
    ProjectFiles out;
    out.root = QDir::cleanPath(root);
    const QDir base(out.root);
    QStringList pending{out.root};
    int seen = 0;
    while (!pending.isEmpty() && !(stop && stop->load()))
        for (const QFileInfo& one : QDir(pending.takeLast()).entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden |
                                                                           QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            if (++seen > kMostSeen) {
                out.tooMany = true;
                return out;
            }
            if (one.isDir()) {
                if (!vendoredFolder(one.fileName()) && !one.isJunction() && !builtFolder(one.absoluteFilePath()))
                    pending.append(one.absoluteFilePath());
            } else if (forDesk(one.fileName(), one.size())) {
                out.files.append(base.relativeFilePath(one.absoluteFilePath()));
            } else {
                ++out.others;
            }
        }
    // Lo de fuera antes que lo de dentro, y en orden: es como se lee un proyecto.
    std::sort(out.files.begin(), out.files.end(), [](const QString& a, const QString& b) {
        const auto deep = [](const QString& path) { return path.count(QLatin1Char('/')); };
        return deep(a) != deep(b) ? deep(a) < deep(b) : a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return out;
}

bool SkippedFolders::has(const QString& file) {
    return skipped(file.left(file.lastIndexOf(QLatin1Char('/'))));
}

bool SkippedFolders::skipped(const QString& folder) {
    if (folder.size() <= m_root.size())
        return false;
    if (const auto known = m_seen.constFind(folder); known != m_seen.cend())
        return *known;
    const qsizetype slash = folder.lastIndexOf(QLatin1Char('/'));
    const bool skip = vendoredFolder(folder.mid(slash + 1)) || skipped(folder.left(slash)) || builtFolder(folder);
    m_seen.insert(folder, skip);
    return skip;
}

QString projectMap(const QStringList& files, int maxChars) {
    for (int deep = 5; deep > 0; --deep) {
        QMap<QString, int> folders;
        for (const QString& file : files)
            if (file.contains(QLatin1Char('/')))
                ++folders[file.section(QLatin1Char('/'), 0, -2).section(QLatin1Char('/'), 0, deep - 1)];
        QStringList parts;
        for (auto one = folders.cbegin(); one != folders.cend(); ++one)
            parts.append(QStringLiteral("%1/ (%2)").arg(one.key()).arg(one.value()));
        const QString text = parts.join(QStringLiteral(", "));
        if (text.size() <= maxChars)
            return text;
        if (deep == 1)
            return text.left(text.lastIndexOf(QLatin1Char(','), maxChars)) + QStringLiteral(", …");
    }
    return {};
}

}
