#include "hexcore/engine_manager.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTimer>
#include <QVersionNumber>

#include <algorithm>

#include "hexcore/file_download.hpp"
#include "hexcore/version.hpp"

namespace hexcore {

namespace {
const QLatin1String kMarker("engine.json");
// Se deja este margen libre en el disco además de lo que ocupa el motor.
const qint64 kSpareBytes = 256LL * 1024 * 1024;

bool safeName(const QString& name) {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._+-]{0,99}$"));
    return pattern.match(name).hasMatch() && !name.contains(QLatin1String(".."));
}

QString gigabytes(qint64 bytes) {
    return QString::number(double(bytes) / (1024.0 * 1024 * 1024), 'f', 1);
}

// Las versiones son fechas con puntos («2026.12.05»): se comparan por números y,
// si no lo son, como texto.
bool newer(const QString& a, const QString& b) {
    const QVersionNumber va = QVersionNumber::fromString(a), vb = QVersionNumber::fromString(b);
    if (!va.isNull() && !vb.isNull() && va != vb)
        return va > vb;
    return a > b;
}
}

qint64 EngineRelease::totalSize() const {
    qint64 total = 0;
    for (const EngineFile& file : files)
        total += file.size;
    return total;
}

QString enginePlatform() {
#if defined(Q_OS_WIN)
    return QStringLiteral("windows-x64");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("linux-x64");
#else
    return QString();
#endif
}

QString defaultEngineManifest() {
    const QString platform = enginePlatform();
    if (platform.isEmpty())
        return {};
    return QStringLiteral("https://github.com/andres-agv/Hector-engine-v1.1/releases/latest/download/engine-%1.json")
        .arg(platform);
}

EngineRelease parseEngineManifest(const QByteArray& json, const QUrl& base, const QString& platform, QString* error) {
    const auto bad = [error](const QString& why) {
        if (error)
            *error = why;
        return EngineRelease{};
    };
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject())
        return bad(QObject::tr("The engine list is not valid JSON: %1").arg(parseError.errorString()));
    const QJsonObject root = doc.object();
    if (root.value(QLatin1String("format")).toString() != QLatin1String("hex-engine")
        || root.value(QLatin1String("version")).toInt() != 1)
        return bad(QObject::tr("The engine list has a format this version of Hex does not know."));
    const QJsonObject engine = root.value(QLatin1String("engine")).toObject();
    EngineRelease release;
    release.version = engine.value(QLatin1String("version")).toString().trimmed();
    release.commit = engine.value(QLatin1String("commit")).toString();
    release.platform = engine.value(QLatin1String("platform")).toString();
    release.runtime = engine.value(QLatin1String("runtime")).toString();
    release.minDriver = engine.value(QLatin1String("min_driver")).toString();
    const QJsonObject notes = engine.value(QLatin1String("notes")).toObject();
    release.notesEn = notes.value(QLatin1String("en")).toString();
    release.notesEs = notes.value(QLatin1String("es")).toString();
    if (!safeName(release.version))
        return bad(QObject::tr("The engine list has no valid version."));
    if (release.platform != platform)
        return bad(QObject::tr("The published engine is for %1, not for this computer (%2).")
                       .arg(release.platform, platform.isEmpty() ? QObject::tr("unknown") : platform));
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
    bool hasRuntime = false;
    for (const QJsonValue& value : engine.value(QLatin1String("files")).toArray()) {
        const QJsonObject item = value.toObject();
        EngineFile file;
        file.name = item.value(QLatin1String("name")).toString();
        file.size = qint64(item.value(QLatin1String("size")).toDouble());
        file.sha256 = item.value(QLatin1String("sha256")).toString().toLower().toLatin1();
        file.url = base.resolved(QUrl(item.value(QLatin1String("url")).toString(file.name)));
        if (!safeName(file.name) || file.name == kMarker || file.size <= 0
            || !hex.match(QString::fromLatin1(file.sha256)).hasMatch()
            || (file.url.scheme() != QLatin1String("https") && file.url.scheme() != QLatin1String("http")
                && !file.url.isLocalFile()))
            return bad(QObject::tr("The engine list has a file that is not valid (%1).").arg(file.name));
        for (const EngineFile& other : std::as_const(release.files))
            if (other.name.compare(file.name, Qt::CaseInsensitive) == 0)
                return bad(QObject::tr("The engine list has %1 twice.").arg(file.name));
        hasRuntime = hasRuntime || file.name == release.runtime;
        release.files.append(file);
    }
    if (!hasRuntime)
        return bad(QObject::tr("The engine list does not say which file is the engine."));
    if (error)
        error->clear();
    return release;
}

EngineManager::EngineManager(QObject* parent) : QObject(parent) {}

EngineManager::~EngineManager() {
    m_removals.waitForDone();
    stopDownload();
}

void EngineManager::setFolder(const QString& folder) {
    if (folder == m_folder)
        return;
    stopDownload();
    m_folder = folder;
    if (m_state != QLatin1String("idle"))
        m_state = QStringLiteral("idle");
    refreshInstalled();
    notify(true);
}

void EngineManager::setManifestUrl(const QUrl& url) {
    if (url == m_manifestUrl)
        return;
    m_manifestUrl = url;
    m_manifestState = QStringLiteral("idle");
    m_manifestError.clear();
    notify(true);
}

QString EngineManager::versionFolder(const QString& version) const {
    return QDir(m_folder).filePath(version);
}

QStringList EngineManager::oldVersionFolders(const QStringList& keep) const {
    QStringList old;
    if (m_folder.isEmpty())
        return old;
    const auto same = [](const QString& a, const QString& b) {
        return QDir::cleanPath(QDir::fromNativeSeparators(a)).compare(QDir::cleanPath(QDir::fromNativeSeparators(b)),
                                                                      Qt::CaseInsensitive) == 0;
    };
    for (const QFileInfo& dir : QDir(m_folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        // Solo lo que instaló Hex: su marca, con la versión que dice la carpeta.
        QFile marker(QDir(dir.absoluteFilePath()).filePath(kMarker));
        if (!marker.open(QIODevice::ReadOnly))
            continue;
        const QString version = QJsonDocument::fromJson(marker.readAll()).object().value(QLatin1String("version")).toString();
        if (version != dir.fileName() || version == m_installedVersion)
            continue;
        const bool used = std::any_of(keep.cbegin(), keep.cend(), [&](const QString& runtime) {
            return !runtime.isEmpty() && same(QFileInfo(runtime).absolutePath(), dir.absoluteFilePath());
        });
        if (!used)
            old.append(dir.absoluteFilePath());
    }
    return old;
}

void EngineManager::removeOldVersions(const QStringList& keep) {
    // Sin una más nueva instalada no hay «viejas»: no se toca nada.
    if (m_installedVersion.isEmpty())
        return;
    const QStringList old = oldVersionFolders(keep);
    if (old.isEmpty())
        return;
    m_removals.start([old] {
        for (const QString& folder : old) {
            // La marca, la última: si algo no se deja borrar, la carpeta
            // sigue siendo reconocible y se vuelve a intentar otro día.
            bool all = true;
            QDir dir(folder);
            for (const QFileInfo& entry : dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
                if (entry.fileName() == kMarker)
                    continue;
                const bool gone = entry.isDir() && !entry.isSymLink() ? QDir(entry.absoluteFilePath()).removeRecursively()
                                                                      : QFile::remove(entry.absoluteFilePath());
                all = all && gone;
            }
            if (all && QFile::remove(dir.filePath(kMarker)))
                QDir().rmdir(folder);
        }
    });
}

void EngineManager::waitForRemovals() {
    m_removals.waitForDone();
}

void EngineManager::refreshInstalled() {
    QString best, runtime;
    if (!m_folder.isEmpty()) {
        const QFileInfoList dirs = QDir(m_folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo& dir : dirs) {
            QFile marker(QDir(dir.absoluteFilePath()).filePath(kMarker));
            if (!marker.open(QIODevice::ReadOnly))
                continue;
            const QJsonObject info = QJsonDocument::fromJson(marker.readAll()).object();
            const QString version = info.value(QLatin1String("version")).toString();
            const QString exe = QDir(dir.absoluteFilePath()).filePath(info.value(QLatin1String("runtime")).toString());
            if (version != dir.fileName() || !safeName(info.value(QLatin1String("runtime")).toString())
                || !QFileInfo(exe).isFile())
                continue;
            if (best.isEmpty() || newer(version, best)) {
                best = version;
                runtime = QDir::toNativeSeparators(exe);
            }
        }
    }
    if (best == m_installedVersion && runtime == m_installedRuntime)
        return;
    m_installedVersion = best;
    m_installedRuntime = runtime;
    notify(true);
}

QVariantMap EngineManager::available() const {
    if (m_release.version.isEmpty())
        return {};
    return {{QStringLiteral("version"), m_release.version},
            {QStringLiteral("size"), m_release.totalSize()},
            {QStringLiteral("notesEn"), m_release.notesEn},
            {QStringLiteral("notesEs"), m_release.notesEs},
            {QStringLiteral("minDriver"), m_release.minDriver}};
}

bool EngineManager::olderThan(const QString& version) const {
    return !m_installedVersion.isEmpty() && newer(version, m_installedVersion);
}

bool EngineManager::updateAvailable() const {
    return !m_release.version.isEmpty() && m_release.version != m_installedVersion
           && (m_installedVersion.isEmpty() || newer(m_release.version, m_installedVersion));
}

qint64 EngineManager::received() const {
    if (m_state == QLatin1String("installed"))
        return total();
    return m_doneBytes + (m_download ? m_download->received() : 0);
}

void EngineManager::check() {
    if (m_manifestReply || !m_manifestUrl.isValid() || m_manifestUrl.isEmpty())
        return;
    m_manifestState = QStringLiteral("loading");
    m_manifestError.clear();
    notify(true);
    QNetworkRequest request(m_manifestUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Hex-core/%1").arg(version()));
    request.setTransferTimeout(30000);
    m_manifestReply = m_network.get(request);
    QNetworkReply* reply = m_manifestReply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (m_manifestReply != reply)
            return;
        m_manifestReply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status >= 400) {
            m_manifestState = QStringLiteral("error");
            m_manifestError = status == 404
                ? tr("There is no engine published for this computer yet.")
                : tr("Could not get the engine list: %1")
                      .arg(status >= 400 ? tr("the server answered %1").arg(status) : reply->errorString());
            notify(true);
            return;
        }
        QString error;
        const EngineRelease release = parseEngineManifest(reply->readAll(), reply->url(), enginePlatform(), &error);
        if (release.version.isEmpty()) {
            m_manifestState = QStringLiteral("error");
            m_manifestError = error;
            notify(true);
            return;
        }
        // Lo que se está bajando no cambia por debajo.
        if (!m_download)
            m_release = release;
        m_manifestState = QStringLiteral("ready");
        if (m_state == QLatin1String("idle") && !m_release.version.isEmpty()
            && QFileInfo::exists(versionFolder(m_release.version)) && m_release.version != m_installedVersion) {
            // Hay algo bajado de antes, sin acabar.
            qint64 have = 0;
            for (const EngineFile& file : std::as_const(m_release.files))
                have += FileDownload::bytesOnDisk({file.url, QDir(versionFolder(m_release.version)).filePath(file.name),
                                                   file.size, file.sha256});
            if (have > 0) {
                m_state = QStringLiteral("paused");
                m_doneBytes = have;
            }
        }
        notify(true);
    });
}

void EngineManager::install() {
    if (m_download || m_release.version.isEmpty())
        return;
    m_error.clear();
    if (m_folder.isEmpty() || !QDir().mkpath(versionFolder(m_release.version))) {
        m_state = QStringLiteral("failed");
        m_error = tr("The engine folder cannot be used.");
        notify(true);
        return;
    }
    qint64 have = 0;
    for (const EngineFile& file : std::as_const(m_release.files))
        have += FileDownload::bytesOnDisk({file.url, QDir(versionFolder(m_release.version)).filePath(file.name),
                                           file.size, file.sha256});
    const QStorageInfo disk(m_folder);
    const qint64 needed = m_release.totalSize() - have + kSpareBytes;
    if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < needed) {
        m_state = QStringLiteral("failed");
        m_error = tr("There is not enough free space: it needs %1 GB and there are %2 GB free.")
                      .arg(gigabytes(needed), gigabytes(disk.bytesAvailable()));
        notify(true);
        return;
    }
    m_fileIndex = 0;
    m_doneBytes = 0;
    nextFile();
}

void EngineManager::nextFile() {
    const QString dir = versionFolder(m_release.version);
    if (m_fileIndex >= m_release.files.size()) {
        // Todos bajados y comprobados: la marca de instalado va la última. En
        // Linux lo bajado no se puede ejecutar hasta darle permiso.
        const QString runtime = QDir(dir).filePath(m_release.runtime);
        QFile::setPermissions(runtime, QFile::permissions(runtime) | QFileDevice::ExeOwner | QFileDevice::ExeGroup
                                           | QFileDevice::ExeOther);
        QJsonObject info{{QStringLiteral("version"), m_release.version},
                         {QStringLiteral("commit"), m_release.commit},
                         {QStringLiteral("platform"), m_release.platform},
                         {QStringLiteral("runtime"), m_release.runtime},
                         {QStringLiteral("installed"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
        QSaveFile marker(QDir(dir).filePath(kMarker));
        if (!marker.open(QIODevice::WriteOnly) || marker.write(QJsonDocument(info).toJson()) < 0 || !marker.commit()) {
            m_state = QStringLiteral("failed");
            m_error = tr("Could not finish installing the engine: %1").arg(marker.errorString());
            notify(true);
            return;
        }
        m_state = QStringLiteral("installed");
        refreshInstalled();
        notify(true);
        emit installed(m_release.version, QDir::toNativeSeparators(QDir(dir).filePath(m_release.runtime)));
        return;
    }
    const EngineFile& file = m_release.files.at(m_fileIndex);
    m_download = new FileDownload(&m_network, {file.url, QDir(dir).filePath(file.name), file.size, file.sha256}, this);
    connect(m_download, &FileDownload::progress, this, [this] {
        if (!m_download)
            return;
        const QString state = m_download->state();
        const bool moved = (state == QLatin1String("downloading") || state == QLatin1String("verifying")) && state != m_state;
        if (moved)
            m_state = state;
        notify(moved);
    });
    connect(m_download, &FileDownload::finished, this, [this](bool ok) {
        FileDownload* done = m_download;
        m_download = nullptr;
        done->deleteLater();
        if (!ok) {
            // Si lo bajado de este fichero se guardó (la red se cortó), se puede seguir;
            // si se tiró (no cuadraba), hay que intentarlo de nuevo.
            m_state = done->received() > 0 ? QStringLiteral("paused") : QStringLiteral("failed");
            m_doneBytes += done->received();
            m_error = done->error();
            notify(true);
            return;
        }
        m_doneBytes += done->spec().size;
        ++m_fileIndex;
        nextFile();
    });
    m_download->start();
}

void EngineManager::pause() {
    if (!m_download)
        return;
    FileDownload* running = m_download;
    m_download = nullptr;
    const qint64 got = running->received();
    running->stop();
    running->deleteLater();
    m_doneBytes += got;
    m_state = QStringLiteral("paused");
    notify(true);
}

void EngineManager::stopDownload() {
    if (!m_download)
        return;
    FileDownload* running = m_download;
    m_download = nullptr;
    running->stop();
    running->deleteLater();
}

// `force`: cambió el estado. Sin él es solo que la descarga avanza: se avisa
// aparte y como mucho cada `m_progressMs`.
void EngineManager::notify(bool force) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (force) {
        m_lastNotify = now;
        emit changed();
        emit progressChanged();
        return;
    }
    if (now - m_lastNotify >= m_progressMs) {
        m_lastNotify = now;
        emit progressChanged();
    } else if (!m_notifyPending) {
        m_notifyPending = true;
        QTimer::singleShot(m_progressMs, this, [this] {
            m_notifyPending = false;
            m_lastNotify = QDateTime::currentMSecsSinceEpoch();
            emit progressChanged();
        });
    }
}

}
