#include "hexcore/app_updater.hpp"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTimer>
#include <QVersionNumber>

#include "hexcore/engine_manager.hpp"
#include "hexcore/file_download.hpp"
#include "hexcore/version.hpp"

#if defined(Q_OS_UNIX)
#include <cstdio>
#include <unistd.h>
#endif

namespace hexcore {

namespace {
// Se deja este margen libre en el disco además de lo que ocupa el instalador.
const qint64 kSpareBytes = 64LL * 1024 * 1024;

bool safeName(const QString& name) {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._+-]{0,99}$"));
    return pattern.match(name).hasMatch() && !name.contains(QLatin1String(".."));
}

// Lo que tiene que ser el instalador de cada plataforma.
QString installerSuffix(const QString& platform) {
    return platform.startsWith(QLatin1String("linux")) ? QStringLiteral(".AppImage") : QStringLiteral(".exe");
}
}

QString defaultAppManifest() {
    if (enginePlatform().isEmpty())
        return {};
    return QStringLiteral("https://github.com/andres-agv/Hex-core/releases/latest/download/hex-%1.json")
        .arg(enginePlatform());
}

bool replaceAppImage(const QString& downloaded, const QString& target, QString* error) {
    const auto bad = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };
    const QFileInfo place(target);
    const QString fresh = QDir(place.absolutePath()).filePath(QLatin1Char('.') + place.fileName() + QStringLiteral(".new"));
    QFile::remove(fresh);
    if (!QFile::copy(downloaded, fresh))
        return bad(QObject::tr("Could not write next to %1.").arg(QDir::toNativeSeparators(target)));
    QFile::setPermissions(fresh, QFile::permissions(fresh) | QFileDevice::ExeOwner | QFileDevice::ReadOwner
                                     | QFileDevice::ExeGroup | QFileDevice::ReadGroup | QFileDevice::ExeOther
                                     | QFileDevice::ReadOther);
#if defined(Q_OS_UNIX)
    // De un golpe: quien abra `target` ve el viejo o el nuevo, nunca uno a medias.
    const bool moved = ::rename(QFile::encodeName(fresh).constData(), QFile::encodeName(target).constData()) == 0;
#else
    const bool moved = (!QFile::exists(target) || QFile::remove(target)) && QFile::rename(fresh, target);
#endif
    if (!moved) {
        QFile::remove(fresh);
        return bad(QObject::tr("Could not replace %1.").arg(QDir::toNativeSeparators(target)));
    }
    if (error)
        error->clear();
    return true;
}

bool newerVersion(const QString& a, const QString& b) {
    const QVersionNumber va = QVersionNumber::fromString(a), vb = QVersionNumber::fromString(b);
    if (!va.isNull() && !vb.isNull())
        return va > vb;
    return a > b;
}

AppRelease parseAppManifest(const QByteArray& json, const QUrl& base, const QString& platform, QString* error) {
    const auto bad = [error](const QString& why) {
        if (error)
            *error = why;
        return AppRelease{};
    };
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject())
        return bad(QObject::tr("The update list is not valid JSON: %1").arg(parseError.errorString()));
    const QJsonObject root = doc.object();
    if (root.value(QLatin1String("format")).toString() != QLatin1String("hex-app")
        || root.value(QLatin1String("version")).toInt() != 1)
        return bad(QObject::tr("The update list has a format this version of Hex does not know."));
    const QJsonObject app = root.value(QLatin1String("app")).toObject();
    AppRelease release;
    release.version = app.value(QLatin1String("version")).toString().trimmed();
    release.platform = app.value(QLatin1String("platform")).toString();
    const QJsonObject notes = app.value(QLatin1String("notes")).toObject();
    release.notesEn = notes.value(QLatin1String("en")).toString();
    release.notesEs = notes.value(QLatin1String("es")).toString();
    if (!safeName(release.version) || QVersionNumber::fromString(release.version).isNull())
        return bad(QObject::tr("The update list has no valid version."));
    if (release.platform != platform)
        return bad(QObject::tr("The published version of Hex is for %1, not for this computer (%2).")
                       .arg(release.platform, platform.isEmpty() ? QObject::tr("unknown") : platform));
    const QJsonObject installer = app.value(QLatin1String("installer")).toObject();
    release.installer = installer.value(QLatin1String("name")).toString();
    release.size = qint64(installer.value(QLatin1String("size")).toDouble());
    release.sha256 = installer.value(QLatin1String("sha256")).toString().toLower().toLatin1();
    release.url = base.resolved(QUrl(installer.value(QLatin1String("url")).toString(release.installer)));
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
    if (!safeName(release.installer) || !release.installer.endsWith(installerSuffix(platform), Qt::CaseInsensitive)
        || release.size <= 0 || !hex.match(QString::fromLatin1(release.sha256)).hasMatch()
        || (release.url.scheme() != QLatin1String("https") && release.url.scheme() != QLatin1String("http")
            && !release.url.isLocalFile()))
        return bad(QObject::tr("The update list has an installer that is not valid."));
    if (error)
        error->clear();
    return release;
}

AppUpdater::AppUpdater(QObject* parent) : QObject(parent), m_current(version()) {
    setAppFolder(QCoreApplication::applicationDirPath());
    m_launcher = [](const QString& program, const QStringList& arguments) {
        return QProcess::startDetached(program, arguments);
    };
#if defined(Q_OS_LINUX)
    setAppImage(qEnvironmentVariable("APPIMAGE"));
#endif
}

void AppUpdater::setAppImage(const QString& path) {
    m_appImage = path.isEmpty() || !QFileInfo(path).isFile() ? QString() : QFileInfo(path).absoluteFilePath();
    if (!m_appImage.isEmpty())
        m_installed = true;
}

AppUpdater::~AppUpdater() {
    stopDownload();
}

void AppUpdater::setAppFolder(const QString& folder) {
#if defined(Q_OS_WIN)
    m_installed = !folder.isEmpty() && QFileInfo::exists(QDir(folder).filePath(QStringLiteral("unins000.exe")));
#else
    Q_UNUSED(folder)
    m_installed = !m_appImage.isEmpty();
#endif
}

QStringList AppUpdater::silentArguments() {
    // Con ventana de progreso pero sin preguntas; el instalador cierra lo que
    // quede abierto de Hex y lo vuelve a abrir al acabar.
    return {QStringLiteral("/SILENT"), QStringLiteral("/SP-"), QStringLiteral("/SUPPRESSMSGBOXES"),
            QStringLiteral("/NORESTART"), QStringLiteral("/CLOSEAPPLICATIONS")};
}

void AppUpdater::setFolder(const QString& folder) {
    if (folder == m_folder)
        return;
    stopDownload();
    m_folder = folder;
    m_state = QStringLiteral("idle");
    m_doneBytes = 0;
    notify(true);
}

void AppUpdater::setManifestUrl(const QUrl& url) {
    if (url == m_manifestUrl)
        return;
    m_manifestUrl = url;
    m_manifestState = QStringLiteral("idle");
    m_manifestError.clear();
    notify(true);
}

QVariantMap AppUpdater::available() const {
    if (m_release.version.isEmpty())
        return {};
    return {{QStringLiteral("version"), m_release.version},
            {QStringLiteral("size"), m_release.size},
            {QStringLiteral("notesEn"), m_release.notesEn},
            {QStringLiteral("notesEs"), m_release.notesEs}};
}

bool AppUpdater::updateAvailable() const {
    return !m_release.version.isEmpty() && newerVersion(m_release.version, m_current);
}

qint64 AppUpdater::received() const {
    if (m_state == QLatin1String("ready"))
        return total();
    return m_download ? m_download->received() : m_doneBytes;
}

QString AppUpdater::installerPath() const {
    // Con la versión en el nombre: uno de una versión vieja no se confunde.
    QString name = m_release.installer;
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    name.insert(dot < 0 ? name.size() : dot, QLatin1Char('-') + m_release.version);
    return QDir(m_folder).filePath(name);
}

void AppUpdater::check() {
    if (m_manifestReply || !m_manifestUrl.isValid() || m_manifestUrl.isEmpty())
        return;
    m_manifestState = QStringLiteral("loading");
    m_manifestError.clear();
    notify(true);
    QNetworkRequest request(m_manifestUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Hex-core/%1").arg(version()));
    request.setTransferTimeout(30000);
    // Siempre a la red: una copia guardada por el camino diría que no hay nada nuevo.
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setRawHeader("Cache-Control", "no-cache");
    request.setRawHeader("Pragma", "no-cache");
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
                ? tr("There is no version of Hex published for this computer yet.")
                : tr("Could not look for updates: %1")
                      .arg(status >= 400 ? tr("the server answered %1").arg(status) : reply->errorString());
            notify(true);
            return;
        }
        QString error;
        const AppRelease release = parseAppManifest(reply->readAll(), reply->url(), enginePlatform(), &error);
        if (release.version.isEmpty()) {
            m_manifestState = QStringLiteral("error");
            m_manifestError = error;
            notify(true);
            return;
        }
        // Lo que se está bajando no cambia por debajo.
        if (!m_download && m_state != QLatin1String("ready")) {
            m_release = release;
            m_state = QStringLiteral("idle");
            m_doneBytes = 0;
            // Algo bajado de antes, sin acabar o sin instalar: se sigue desde ahí.
            if (updateAvailable() && !m_folder.isEmpty()) {
                const qint64 have = FileDownload::bytesOnDisk({m_release.url, installerPath(), m_release.size, m_release.sha256});
                if (have > 0) {
                    m_state = QStringLiteral("paused");
                    m_doneBytes = have;
                }
            }
        }
        m_manifestState = QStringLiteral("ready");
        notify(true);
    });
}

void AppUpdater::download() {
    if (m_download || !updateAvailable() || m_state == QLatin1String("ready"))
        return;
    m_error.clear();
    if (m_folder.isEmpty() || !QDir().mkpath(m_folder)) {
        m_state = QStringLiteral("failed");
        m_error = tr("The updates folder cannot be used.");
        notify(true);
        return;
    }
    // Los instaladores de otras versiones ya no sirven.
    const QString keep = QFileInfo(installerPath()).fileName();
    const QString suffix = QFileInfo(m_release.installer).suffix();
    const QFileInfoList old = QDir(m_folder).entryInfoList(
        {QStringLiteral("*.") + suffix, QStringLiteral("*.") + suffix + QStringLiteral(".part")}, QDir::Files);
    for (const QFileInfo& file : old)
        if (file.fileName() != keep && file.fileName() != keep + QStringLiteral(".part"))
            QFile::remove(file.absoluteFilePath());
    const FileDownload::Spec spec{m_release.url, installerPath(), m_release.size, m_release.sha256};
    const QStorageInfo disk(m_folder);
    const qint64 needed = m_release.size - FileDownload::bytesOnDisk(spec) + kSpareBytes;
    if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < needed) {
        m_state = QStringLiteral("failed");
        m_error = tr("There is not enough free space to download the update.");
        notify(true);
        return;
    }
    m_download = new FileDownload(&m_network, spec, this);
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
            m_state = done->received() > 0 ? QStringLiteral("paused") : QStringLiteral("failed");
            m_doneBytes = done->received();
            m_error = done->error();
            notify(true);
            return;
        }
        m_state = QStringLiteral("ready");
        m_doneBytes = m_release.size;
        notify(true);
    });
    m_download->start();
}

void AppUpdater::pause() {
    if (!m_download)
        return;
    FileDownload* running = m_download;
    m_download = nullptr;
    m_doneBytes = running->received();
    running->stop();
    running->deleteLater();
    m_state = QStringLiteral("paused");
    notify(true);
}

bool AppUpdater::openAppImage(const QString& path) {
    // Cuando este Hex se haya cerrado del todo (y guardado la conversación).
    const QString wait = QStringLiteral("while kill -0 %1 2>/dev/null; do sleep 0.2; done; exec \"$0\"")
                             .arg(QCoreApplication::applicationPid());
    return m_launcher(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), wait, path});
}

// El fichero sigue siendo el que se comprobó al bajarlo. Entre «listo» e
// «instalar» pueden pasar días, y lo que se lanza se ejecuta.
bool AppUpdater::installerIntact() const {
    QFile file(installerPath());
    if (!file.open(QIODevice::ReadOnly) || file.size() != m_release.size)
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) && hash.result().toHex() == m_release.sha256;
}

void AppUpdater::installNow() {
    if (m_state != QLatin1String("ready"))
        return;
    if (!installerIntact()) {
        QFile::remove(installerPath());
        m_state = QStringLiteral("failed");
        m_doneBytes = 0;
        m_error = tr("The downloaded file is not the one that was checked. Download it again.");
        notify(true);
        return;
    }
    if (m_release.installer.endsWith(QLatin1String(".AppImage"))) {
        const QString downloaded = installerPath();
        QString why;
        if (!m_appImage.isEmpty()) {
            // Este Hex es un AppImage: el nuevo ocupa su sitio.
            if (!QFileInfo::exists(downloaded) || !replaceAppImage(downloaded, m_appImage, &why)) {
                m_state = QStringLiteral("failed");
                m_error = why.isEmpty() ? tr("Could not open the new version.") : why;
                notify(true);
                return;
            }
            QFile::remove(downloaded);
            if (!openAppImage(m_appImage)) {
                m_state = QStringLiteral("failed");
                m_error = tr("Hex was updated, but could not open again. Open it yourself.");
                notify(true);
                return;
            }
        } else {
            // Una compilación: se abre el AppImage nuevo tal cual, desde la carpeta de actualizaciones.
            QFile::setPermissions(downloaded, QFile::permissions(downloaded) | QFileDevice::ExeOwner);
            if (!QFileInfo::exists(downloaded) || !openAppImage(downloaded)) {
                m_state = QStringLiteral("failed");
                m_error = tr("Could not open the new version.");
                notify(true);
                return;
            }
        }
        emit quitRequested();
        return;
    }
    const QString path = QDir::toNativeSeparators(installerPath());
    if (!QFileInfo::exists(path) || !m_launcher(path, m_installed ? silentArguments() : QStringList())) {
        m_state = QStringLiteral("failed");
        m_error = tr("Could not open the installer.");
        notify(true);
        return;
    }
    emit quitRequested();
}

void AppUpdater::stopDownload() {
    if (!m_download)
        return;
    FileDownload* running = m_download;
    m_download = nullptr;
    running->stop();
    running->deleteLater();
}

// `force`: cambió el estado. Sin él es solo que la descarga avanza: se avisa
// aparte y como mucho cada `m_progressMs`.
void AppUpdater::notify(bool force) {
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
