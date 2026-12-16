#include "hexcore/own_folders.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QMutex>

namespace hexcore {

namespace {

QMutex& guard() {
    static QMutex mutex;
    return mutex;
}

QStringList& stored() {
    static QStringList folders;
    return folders;
}

QString clean(const QString& path) {
    QString out = QDir::cleanPath(QDir::fromNativeSeparators(path.trimmed()));
    while (out.size() > 1 && out.endsWith(QLatin1Char('/')) && !out.endsWith(QLatin1String(":/")))
        out.chop(1);
    return out;
}

Qt::CaseSensitivity sensitivity() {
#ifdef Q_OS_WIN
    return Qt::CaseInsensitive;
#else
    return Qt::CaseSensitive;
#endif
}

// `path` es `folder` o está dentro.
bool within(const QString& path, const QString& folder) {
    if (folder.isEmpty() || path.isEmpty())
        return false;
    if (path.compare(folder, sensitivity()) == 0)
        return true;
    const QString base = folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/');
    return path.startsWith(base, sensitivity());
}

}

void setOwnFolders(const QStringList& folders) {
    QStringList cleaned;
    for (const QString& folder : folders) {
        const QString path = clean(folder);
        // Una raíz de disco no puede ser «de Hex».
        if (!path.isEmpty() && !QDir(path).isRoot() && !cleaned.contains(path, sensitivity()))
            cleaned.append(path);
    }
    QMutexLocker lock(&guard());
    stored() = cleaned;
}

QStringList ownFolders() {
    QStringList folders;
    {
        QMutexLocker lock(&guard());
        folders = stored();
    }
    if (QCoreApplication::instance()) {
        const QString program = clean(QCoreApplication::applicationDirPath());
        if (!program.isEmpty() && !QDir(program).isRoot() && !folders.contains(program, sensitivity()))
            folders.append(program);
    }
    return folders;
}

bool insideHex(const QString& given) {
    const QString path = clean(given);
    for (const QString& folder : ownFolders())
        if (within(path, folder))
            return true;
    return false;
}

bool touchesHex(const QString& given) {
    const QString path = clean(given);
    for (const QString& folder : ownFolders())
        if (within(path, folder) || within(folder, path))
            return true;
    return false;
}

}
