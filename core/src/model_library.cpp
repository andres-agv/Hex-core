#include "hexcore/model_library.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTimer>

#include "hexcore/version.hpp"

namespace hexcore {

namespace {

const qint64 kMaxCatalogBytes = 4 * 1024 * 1024;
// Lo que se deja libre en el disco además del modelo.
const qint64 kSpareBytes = 256LL * 1024 * 1024;
// Lo bajado antes se vuelve a leer en trozos de este tamaño, para no parar la
// ventana mientras se calcula su huella.
const qint64 kHashChunk = 16LL * 1024 * 1024;
// Sin recibir nada en este tiempo, la descarga se da por cortada.
const int kStallMs = 60000;

QString text(const QJsonValue& value) {
    return value.isString() ? value.toString().trimmed() : QString();
}

QString gigabytes(qint64 bytes) {
    return QString::number(double(bytes) / (1024.0 * 1024 * 1024), 'f', 1);
}

}

bool isModelFileName(const QString& name) {
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._+-]{0,199}\\.hnf$"));
    return shape.match(name).hasMatch() && !name.contains(QLatin1String(".."));
}

QList<CatalogModel> parseCatalog(const QByteArray& json, const QUrl& base, QString* error, int* skipped) {
    QList<CatalogModel> models;
    int bad = 0;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    const QJsonObject root = document.object();
    if (parseError.error != QJsonParseError::NoError || !document.isObject()
        || root.value(QLatin1String("format")).toString() != QLatin1String("hex-catalog")) {
        if (error)
            *error = ModelLibrary::tr("That is not a model catalog.");
        return {};
    }
    if (root.value(QLatin1String("version")).toInt() != 1) {
        if (error)
            *error = ModelLibrary::tr("The catalog is in a newer format; update Hex-core to read it.");
        return {};
    }
    QStringList ids;
    static const QRegularExpression hex64(QStringLiteral("^[0-9a-f]{64}$"));
    for (const QJsonValue& value : root.value(QLatin1String("models")).toArray()) {
        const QJsonObject entry = value.toObject();
        CatalogModel model;
        model.id = text(entry.value(QLatin1String("id")));
        model.name = text(entry.value(QLatin1String("name")));
        model.family = text(entry.value(QLatin1String("family")));
        const QJsonValue about = entry.value(QLatin1String("about"));
        model.aboutEn = about.isString() ? text(about) : text(about.toObject().value(QLatin1String("en")));
        model.aboutEs = about.isString() ? text(about) : text(about.toObject().value(QLatin1String("es")));
        model.parameters = text(entry.value(QLatin1String("parameters")));
        model.quantization = text(entry.value(QLatin1String("quantization")));
        model.vision = entry.value(QLatin1String("vision")).toBool();
        model.tools = entry.value(QLatin1String("tools")).toBool();
        model.thinking = entry.value(QLatin1String("thinking")).toBool();
        model.memoryGb = qMax(0.0, entry.value(QLatin1String("memory_gb")).toDouble());
        model.minEngine = text(entry.value(QLatin1String("min_engine")));
        model.file = text(entry.value(QLatin1String("file")));
        model.size = entry.value(QLatin1String("size")).toInteger();
        model.sha256 = text(entry.value(QLatin1String("sha256"))).toLower().toLatin1();
        const QString url = text(entry.value(QLatin1String("url")));
        model.url = base.resolved(QUrl(url.isEmpty() ? model.file : url));
        const bool web = model.url.scheme() == QLatin1String("https") || model.url.scheme() == QLatin1String("http")
                         || model.url.isLocalFile();
        if (model.id.isEmpty() || ids.contains(model.id) || model.name.isEmpty() || !isModelFileName(model.file)
            || model.size <= 0 || !hex64.match(QString::fromLatin1(model.sha256)).hasMatch() || !model.url.isValid()
            || !web) {
            ++bad;
            continue;
        }
        ids.append(model.id);
        models.append(model);
    }
    if (skipped)
        *skipped = bad;
    if (error)
        error->clear();
    return models;
}

ModelLibrary::ModelLibrary(QObject* parent) : QObject(parent) {
    m_lastProgress.start();
}

ModelLibrary::~ModelLibrary() {
    // Lo que se esté bajando se queda en su .part, para seguir otro día.
    for (const auto& job : std::as_const(m_jobs))
        stop(*job);
}

void ModelLibrary::setFolder(const QString& folder) {
    const QString clean = folder.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(folder));
    if (clean == m_folder)
        return;
    for (const auto& job : std::as_const(m_jobs))
        stop(*job);
    m_jobs.clear();
    m_folder = clean;
    emit folderChanged();
    refreshInstalled();
    changed(true);
}

void ModelLibrary::setCatalogUrl(const QUrl& url) {
    if (url == m_catalogUrl)
        return;
    m_catalogUrl = url;
    if (m_catalogReply) {
        m_catalogReply->abort();
        m_catalogReply = nullptr;
    }
    m_models.clear();
    m_catalogState = QStringLiteral("idle");
    m_catalogError.clear();
    emit catalogChanged();
}

void ModelLibrary::refreshCatalog() {
    if (m_catalogReply)
        return;
    if (m_catalogUrl.isEmpty() || !m_catalogUrl.isValid()) {
        m_catalogState = QStringLiteral("error");
        m_catalogError = tr("There is no catalog address.");
        emit catalogChanged();
        return;
    }
    m_catalogState = QStringLiteral("loading");
    m_catalogError.clear();
    emit catalogChanged();
    QNetworkRequest request(m_catalogUrl);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Hex-core/%1").arg(version()));
    request.setTransferTimeout(30000);
    QNetworkReply* reply = m_network.get(request);
    m_catalogReply = reply;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > kMaxCatalogBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (m_catalogReply != reply)
            return;
        m_catalogReply = nullptr;
        const QByteArray body = reply->readAll();
        QString error;
        if (reply->error() != QNetworkReply::NoError) {
            error = body.size() > kMaxCatalogBytes ? tr("The catalog is too big.")
                                                   : tr("Could not get the catalog: %1").arg(reply->errorString());
        } else {
            const QUrl base = reply->url().isValid() ? reply->url() : m_catalogUrl;
            m_models = parseCatalog(body, base, &error);
        }
        if (!error.isEmpty())
            m_models.clear();
        m_catalogState = error.isEmpty() ? QStringLiteral("ready") : QStringLiteral("error");
        m_catalogError = error;
        refreshInstalled();
        changed(true);
    });
}

void ModelLibrary::refreshInstalled() {
    QVariantList list;
    if (!m_folder.isEmpty()) {
        const QFileInfoList files = QDir(m_folder).entryInfoList({QStringLiteral("*.hnf")}, QDir::Files, QDir::Name);
        for (const QFileInfo& info : files) {
            QString catalogName;
            for (const CatalogModel& model : std::as_const(m_models))
                if (model.file == info.fileName())
                    catalogName = model.name;
            list.append(QVariantMap{{QStringLiteral("file"), info.fileName()},
                                    {QStringLiteral("path"), QDir::toNativeSeparators(info.absoluteFilePath())},
                                    {QStringLiteral("size"), info.size()},
                                    {QStringLiteral("catalogName"), catalogName}});
        }
    }
    if (list == m_installed)
        return;
    m_installed = list;
    emit installedChanged();
}

QVariantList ModelLibrary::catalog() const {
    QVariantList list;
    for (const CatalogModel& model : m_models) {
        QString state = QStringLiteral("available");
        qint64 received = 0;
        QString error;
        if (const auto job = m_jobs.value(model.id)) {
            state = job->state;
            received = job->received;
            error = job->error;
        } else if (!m_folder.isEmpty()) {
            const QFileInfo done(QDir(m_folder).filePath(model.file));
            const QFileInfo part(partPath(model));
            if (done.exists() && done.size() == model.size) {
                state = QStringLiteral("installed");
                received = model.size;
            } else if (part.exists()) {
                state = QStringLiteral("paused");
                received = part.size();
            }
        }
        list.append(QVariantMap{
            {QStringLiteral("id"), model.id},
            {QStringLiteral("name"), model.name},
            {QStringLiteral("family"), model.family},
            {QStringLiteral("aboutEn"), model.aboutEn},
            {QStringLiteral("aboutEs"), model.aboutEs},
            {QStringLiteral("parameters"), model.parameters},
            {QStringLiteral("quantization"), model.quantization},
            {QStringLiteral("vision"), model.vision},
            {QStringLiteral("tools"), model.tools},
            {QStringLiteral("thinking"), model.thinking},
            {QStringLiteral("memoryGb"), model.memoryGb},
            {QStringLiteral("minEngine"), model.minEngine},
            {QStringLiteral("file"), model.file},
            {QStringLiteral("size"), model.size},
            {QStringLiteral("state"), state},
            {QStringLiteral("received"), received},
            {QStringLiteral("error"), error},
        });
    }
    return list;
}

const CatalogModel* ModelLibrary::find(const QString& id) const {
    for (const CatalogModel& model : m_models)
        if (model.id == id)
            return &model;
    return nullptr;
}

QString ModelLibrary::partPath(const CatalogModel& model) const {
    return QDir(m_folder).filePath(model.file + QStringLiteral(".part"));
}

QString ModelLibrary::pathOf(const QString& file) const {
    if (m_folder.isEmpty() || !isModelFileName(file))
        return {};
    return QDir::toNativeSeparators(QDir(m_folder).filePath(file));
}

void ModelLibrary::download(const QString& id) {
    const CatalogModel* model = find(id);
    if (!model)
        return;
    if (const auto running = m_jobs.value(id);
        running && (running->state == QLatin1String("downloading") || running->state == QLatin1String("verifying")))
        return;
    auto job = std::make_shared<Job>();
    job->id = id;
    job->total = model->size;
    m_jobs.insert(id, job);
    if (m_folder.isEmpty() || !QDir().mkpath(m_folder)) {
        fail(*job, tr("The models folder cannot be used."), false);
        return;
    }
    start(*job, *model);
}

void ModelLibrary::start(Job& job, const CatalogModel& model) {
    const QString part = partPath(model);
    qint64 have = QFileInfo(part).size();
    if (have > model.size) {
        QFile::remove(part);
        have = 0;
    }
    const QStorageInfo disk(m_folder);
    if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < model.size - have + kSpareBytes) {
        fail(job, tr("There is not enough free space: it needs %1 GB and there are %2 GB free.")
                      .arg(gigabytes(model.size - have + kSpareBytes), gigabytes(disk.bytesAvailable())),
             true);
        return;
    }
    job.file = std::make_unique<QFile>(part);
    if (!job.file->open(QIODevice::ReadWrite)) {
        fail(job, tr("Could not write in the models folder: %1").arg(job.file->errorString()), false);
        return;
    }
    job.hash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    job.received = 0;
    job.error.clear();
    // Lo que ya se había bajado se vuelve a leer para seguir con su huella.
    job.state = have > 0 ? QStringLiteral("verifying") : QStringLiteral("downloading");
    changed(true);
    if (have > 0)
        hashExisting(job.id, have);
    else
        request(job, model);
}

void ModelLibrary::hashExisting(const QString& id, qint64 have) {
    const auto job = m_jobs.value(id);
    const CatalogModel* model = find(id);
    if (!job || !model || job->state != QLatin1String("verifying") || !job->file)
        return;
    const QByteArray chunk = job->file->read(qMin(kHashChunk, have - job->received));
    if (chunk.isEmpty()) {
        fail(*job, tr("Could not read what was already downloaded."), false);
        return;
    }
    job->hash->addData(chunk);
    job->received += chunk.size();
    changed();
    if (job->received < have) {
        QTimer::singleShot(0, this, [this, id, have] { hashExisting(id, have); });
        return;
    }
    job->state = QStringLiteral("downloading");
    changed(true);
    request(*job, *model);
}

void ModelLibrary::request(Job& job, const CatalogModel& model) {
    if (job.received >= model.size) {
        finish(job.id);
        return;
    }
    QNetworkRequest request(model.url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Hex-core/%1").arg(version()));
    request.setTransferTimeout(kStallMs);
    if (job.received > 0)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(job.received) + '-');
    job.sawBody = false;
    QNetworkReply* reply = m_network.get(request);
    job.reply = reply;
    const QString id = job.id;
    connect(reply, &QNetworkReply::readyRead, this, [this, id, reply] {
        const auto job = m_jobs.value(id);
        if (!job || job->reply != reply)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!job->sawBody) {
            job->sawBody = true;
            if (status >= 400)
                return;   // se cuenta al acabar
            // El servidor no hizo caso del trozo pedido: se empieza de cero.
            if (job->received > 0 && status != 206) {
                job->file->resize(0);
                job->file->seek(0);
                job->hash->reset();
                job->received = 0;
            }
        }
        if (status >= 400)
            return;
        const QByteArray data = reply->readAll();
        if (job->file->write(data) != data.size()) {
            const QString why = job->file->errorString();
            fail(*job, tr("Could not write the model: %1").arg(why), true);
            return;
        }
        job->hash->addData(data);
        job->received += data.size();
        if (job->received > job->total) {
            fail(*job, tr("The file is bigger than the catalog says; it was thrown away."), false);
            return;
        }
        changed();
    });
    connect(reply, &QNetworkReply::finished, this, [this, id, reply] {
        reply->deleteLater();
        const auto job = m_jobs.value(id);
        if (!job || job->reply != reply)
            return;
        job->reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Se pidió desde el final: ya estaba entero.
        if (status == 416 && job->received == job->total) {
            finish(id);
            return;
        }
        if (reply->error() != QNetworkReply::NoError || status >= 400) {
            const QString why = status >= 400 ? tr("the server answered %1").arg(status) : reply->errorString();
            fail(*job, tr("The download stopped (%1). What was downloaded is kept; it can go on later.").arg(why),
                 true);
            return;
        }
        if (job->received < job->total) {
            fail(*job, tr("The download ended early. What was downloaded is kept; it can go on later."), true);
            return;
        }
        finish(id);
    });
}

void ModelLibrary::finish(const QString& id) {
    const auto job = m_jobs.value(id);
    const CatalogModel* model = find(id);
    if (!job || !model)
        return;
    const QByteArray sum = job->hash->result().toHex();
    job->file->close();
    if (job->received != model->size || sum != model->sha256) {
        fail(*job, tr("The downloaded file does not match the catalog, so it was thrown away. Try again."), false);
        return;
    }
    const QString target = QDir(m_folder).filePath(model->file);
    QFile::remove(target);
    if (!job->file->rename(target)) {
        fail(*job, tr("Could not put the model in its place: %1").arg(job->file->errorString()), true);
        return;
    }
    job->file.reset();
    job->hash.reset();
    m_jobs.remove(id);
    refreshInstalled();
    changed(true);
    emit downloaded(id, QDir::toNativeSeparators(target));
}

void ModelLibrary::fail(Job& job, const QString& error, bool keepPart) {
    stop(job);
    if (!keepPart) {
        if (const CatalogModel* model = find(job.id))
            QFile::remove(partPath(*model));
        job.received = 0;
    }
    job.state = keepPart && job.received > 0 ? QStringLiteral("paused") : QStringLiteral("failed");
    job.error = error;
    changed(true);
}

void ModelLibrary::stop(Job& job) {
    if (QNetworkReply* reply = job.reply) {
        job.reply = nullptr;
        reply->abort();
    }
    if (job.file)
        job.file->close();
    job.file.reset();
    job.hash.reset();
}

void ModelLibrary::pause(const QString& id) {
    const auto job = m_jobs.value(id);
    if (!job)
        return;
    stop(*job);
    // Sin el trabajo, el estado sale del .part que hay en la carpeta.
    m_jobs.remove(id);
    changed(true);
}

void ModelLibrary::discard(const QString& id) {
    if (const auto job = m_jobs.value(id))
        stop(*job);
    m_jobs.remove(id);
    if (const CatalogModel* model = find(id))
        QFile::remove(partPath(*model));
    changed(true);
}

QString ModelLibrary::remove(const QString& file) {
    if (m_folder.isEmpty() || !isModelFileName(file))
        return tr("That is not a model of this folder.");
    QFile model(QDir(m_folder).filePath(file));
    if (!model.exists())
        return tr("It is not there any more.");
    if (!model.remove())
        return tr("Could not delete it: %1").arg(model.errorString());
    refreshInstalled();
    changed(true);
    return {};
}

void ModelLibrary::changed(bool force) {
    // El progreso se avisa como mucho cada `m_progressMs`; lo demás, al momento.
    if (!force && m_lastProgress.elapsed() < m_progressMs) {
        if (!m_progressPending) {
            m_progressPending = true;
            QTimer::singleShot(m_progressMs, this, [this] {
                m_progressPending = false;
                m_lastProgress.restart();
                emit catalogChanged();
            });
        }
        return;
    }
    m_lastProgress.restart();
    emit catalogChanged();
}

}
