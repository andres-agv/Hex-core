#include "hexcore/model_library.hpp"

#include <QDir>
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

QString gigabytes(qint64 bytes) {
    return QString::number(double(bytes) / (1024.0 * 1024 * 1024), 'f', 1);
}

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
    loadCachedCatalog();
    refreshInstalled();
    changed(true);
}

void ModelLibrary::setGpu(const QString& name, qint64 vramBytes) {
    if (name == m_gpuName && vramBytes == m_vramBytes)
        return;
    m_gpuName = name;
    m_vramBytes = qMax<qint64>(0, vramBytes);
    emit gpuChanged();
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
    loadCachedCatalog();
    refreshInstalled();
    emit catalogChanged();
}

QString ModelLibrary::cachePath() const {
    return m_folder.isEmpty() ? QString() : QDir(m_folder).filePath(QStringLiteral(".catalog-cache.json"));
}

// Solo si es del catálogo que está puesto, y sin pisar uno ya leído.
void ModelLibrary::loadCachedCatalog() {
    const QString path = cachePath();
    if (!m_models.isEmpty() || path.isEmpty() || m_catalogUrl.isEmpty())
        return;
    QFile file(path);
    if (file.size() > 2 * kMaxCatalogBytes || !file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject cached = QJsonDocument::fromJson(file.readAll()).object();
    if (cached.value(QStringLiteral("url")).toString() != m_catalogUrl.toString())
        return;
    QString error;
    const QList<CatalogModel> models = parseCatalog(cached.value(QStringLiteral("body")).toString().toUtf8(),
                                                    QUrl(cached.value(QStringLiteral("base")).toString()), &error);
    if (error.isEmpty())
        m_models = models;
}

void ModelLibrary::saveCachedCatalog(const QByteArray& body, const QUrl& base) const {
    const QString path = cachePath();
    if (path.isEmpty() || !QDir().mkpath(m_folder))
        return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("url"), m_catalogUrl.toString()},
                                         {QStringLiteral("base"), base.toString()},
                                         {QStringLiteral("body"), QString::fromUtf8(body)}})
                   .toJson(QJsonDocument::Compact));
    file.commit();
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
            if (error.isEmpty())
                saveCachedCatalog(body, base);
        }
        // Si no se pudo, se queda el último bueno que haya.
        if (!error.isEmpty()) {
            m_models.clear();
            loadCachedCatalog();
        }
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
            // El nombre del catálogo y, si el modelo tiene varias, el de la variante.
            QString catalogName;
            QString variantEn;
            QString variantEs;
            QString kind;
            bool imageChat = true;
            for (const CatalogModel& model : std::as_const(m_models))
                for (const CatalogVariant& variant : model.variants)
                    if (variant.file == info.fileName()) {
                        catalogName = model.name;
                        kind = model.kind;
                        imageChat = model.imageChat;
                        if (model.variants.size() > 1) {
                            variantEn = variant.nameEn;
                            variantEs = variant.nameEs;
                        }
                    }
            list.append(QVariantMap{{QStringLiteral("file"), info.fileName()},
                                    {QStringLiteral("path"), QDir::toNativeSeparators(info.absoluteFilePath())},
                                    {QStringLiteral("size"), info.size()},
                                    {QStringLiteral("catalogName"), catalogName},
                                    {QStringLiteral("variantEn"), variantEn},
                                    {QStringLiteral("variantEs"), variantEs},
                                    {QStringLiteral("kind"), kind},
                                    {QStringLiteral("imageChat"), imageChat}});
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
        bool fits = false;
        const int recommended = recommendedVariant(model, m_vramBytes, &fits);
        QString preferred;
        QString busy;
        QVariantList variants;
        for (int i = 0; i < model.variants.size(); ++i) {
            const CatalogVariant& variant = model.variants[i];
            const QString key = variantKey(model, variant);
            QString state = QStringLiteral("available");
            qint64 received = 0;
            QString error;
            if (const auto job = m_jobs.value(key)) {
                state = job->state;
                received = job->received;
                error = job->error;
            } else if (!m_folder.isEmpty()) {
                const QFileInfo done(QDir(m_folder).filePath(variant.file));
                const QFileInfo part(partPath(variant));
                if (done.exists() && done.size() == variant.size) {
                    state = QStringLiteral("installed");
                    received = variant.size;
                } else if (part.exists()) {
                    state = QStringLiteral("paused");
                    received = part.size();
                }
            }
            if (busy.isEmpty() && state != QLatin1String("available"))
                busy = key;
            if (i == recommended)
                preferred = key;
            variants.append(QVariantMap{
                {QStringLiteral("key"), key},
                {QStringLiteral("id"), variant.id},
                {QStringLiteral("nameEn"), variant.nameEn},
                {QStringLiteral("nameEs"), variant.nameEs},
                {QStringLiteral("quantization"), variant.quantization},
                {QStringLiteral("recipe"), variant.recipe},
                {QStringLiteral("vramGb"), variant.vramGb},
                {QStringLiteral("memoryGb"), variant.memoryGb},
                {QStringLiteral("minEngine"), variant.minEngine},
                {QStringLiteral("file"), variant.file},
                {QStringLiteral("size"), variant.size},
                {QStringLiteral("state"), state},
                {QStringLiteral("received"), received},
                {QStringLiteral("error"), error},
                {QStringLiteral("recommended"), i == recommended},
            });
        }
        if (!busy.isEmpty())
            preferred = busy;
        if (preferred.isEmpty())
            preferred = variantKey(model, model.variants.first());
        list.append(QVariantMap{
            {QStringLiteral("id"), model.id},
            {QStringLiteral("kind"), model.kind},
            {QStringLiteral("name"), model.name},
            {QStringLiteral("family"), model.family},
            {QStringLiteral("aboutEn"), model.aboutEn},
            {QStringLiteral("aboutEs"), model.aboutEs},
            {QStringLiteral("parameters"), model.parameters},
            {QStringLiteral("vision"), model.vision},
            {QStringLiteral("tools"), model.tools},
            {QStringLiteral("thinking"), model.thinking},
            {QStringLiteral("imageChat"), model.imageChat},
            {QStringLiteral("variants"), variants},
            {QStringLiteral("fits"), fits},
            {QStringLiteral("preferred"), preferred},
        });
    }
    return list;
}

const CatalogVariant* ModelLibrary::find(const QString& key) const {
    for (const CatalogModel& model : m_models)
        for (const CatalogVariant& variant : model.variants)
            if (variantKey(model, variant) == key)
                return &variant;
    return nullptr;
}

QString ModelLibrary::partPath(const CatalogVariant& variant) const {
    return QDir(m_folder).filePath(variant.file + QStringLiteral(".part"));
}

QString ModelLibrary::pathOf(const QString& file) const {
    if (m_folder.isEmpty() || !isModelFileName(file))
        return {};
    return QDir::toNativeSeparators(QDir(m_folder).filePath(file));
}

const CatalogModel* ModelLibrary::modelOf(const QString& path) const {
    const QString file = QFileInfo(QDir::fromNativeSeparators(path.trimmed())).fileName();
    for (const CatalogModel& model : m_models)
        for (const CatalogVariant& variant : model.variants)
            if (!file.isEmpty() && variant.file.compare(file, Qt::CaseInsensitive) == 0)
                return &model;
    return nullptr;
}

QString ModelLibrary::kindOf(const QString& path) const {
    const CatalogModel* model = modelOf(path);
    return model ? model->kind : QString();
}

bool ModelLibrary::imageChatOf(const QString& path) const {
    const CatalogModel* model = modelOf(path);
    return !model || model->imageChat;
}

AgentProfile ModelLibrary::agentProfileOf(const QString& path) const {
    const CatalogModel* model = modelOf(path);
    return model ? model->agent : AgentProfile();
}

void ModelLibrary::download(const QString& key) {
    const CatalogVariant* model = find(key);
    if (!model)
        return;
    if (const auto running = m_jobs.value(key);
        running && (running->state == QLatin1String("downloading") || running->state == QLatin1String("verifying")))
        return;
    auto job = std::make_shared<Job>();
    job->key = key;
    job->variant = *model;
    job->total = model->size;
    m_jobs.insert(key, job);
    if (m_folder.isEmpty() || !QDir().mkpath(m_folder)) {
        fail(*job, tr("The models folder cannot be used."), false);
        return;
    }
    start(*job, *model);
}

void ModelLibrary::start(Job& job, const CatalogVariant& model) {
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
        hashExisting(job.key, have);
    else
        request(job, model);
}

void ModelLibrary::hashExisting(const QString& key, qint64 have) {
    const auto job = m_jobs.value(key);
    if (!job || job->state != QLatin1String("verifying") || !job->file)
        return;
    const CatalogVariant* model = &job->variant;
    const QByteArray chunk = job->file->read(qMin(kHashChunk, have - job->received));
    if (chunk.isEmpty()) {
        fail(*job, tr("Could not read what was already downloaded."), false);
        return;
    }
    job->hash->addData(chunk);
    job->received += chunk.size();
    changed();
    if (job->received < have) {
        QTimer::singleShot(0, this, [this, key, have] { hashExisting(key, have); });
        return;
    }
    job->state = QStringLiteral("downloading");
    changed(true);
    request(*job, *model);
}

void ModelLibrary::request(Job& job, const CatalogVariant& model) {
    if (job.received >= model.size) {
        finish(job.key);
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
    const QString key = job.key;
    connect(reply, &QNetworkReply::readyRead, this, [this, key, reply] {
        const auto job = m_jobs.value(key);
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
    connect(reply, &QNetworkReply::finished, this, [this, key, reply] {
        reply->deleteLater();
        const auto job = m_jobs.value(key);
        if (!job || job->reply != reply)
            return;
        job->reply = nullptr;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Se pidió desde el final: ya estaba entero.
        if (status == 416 && job->received == job->total) {
            finish(key);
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
        finish(key);
    });
}

void ModelLibrary::finish(const QString& key) {
    const auto job = m_jobs.value(key);
    if (!job)
        return;
    const CatalogVariant* model = &job->variant;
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
    m_jobs.remove(key);
    refreshInstalled();
    changed(true);
    emit downloaded(key, QDir::toNativeSeparators(target));
}

void ModelLibrary::fail(Job& job, const QString& error, bool keepPart) {
    stop(job);
    if (!keepPart) {
        QFile::remove(partPath(job.variant));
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

void ModelLibrary::pause(const QString& key) {
    const auto job = m_jobs.value(key);
    if (!job)
        return;
    stop(*job);
    // Sin el trabajo, el estado sale del .part que hay en la carpeta.
    m_jobs.remove(key);
    changed(true);
}

void ModelLibrary::discard(const QString& key) {
    // Con una descarga en marcha, su fichero es el de la variante con la que empezó.
    QString part;
    if (const auto job = m_jobs.value(key)) {
        stop(*job);
        part = partPath(job->variant);
    } else if (const CatalogVariant* model = find(key)) {
        part = partPath(*model);
    }
    m_jobs.remove(key);
    if (!part.isEmpty())
        QFile::remove(part);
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

QVariantMap ModelLibrary::progress() const {
    QVariantMap out;
    for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it)
        if (*it)
            out.insert(it.key(), (*it)->received);
    return out;
}

// `force`: cambió algo del catálogo (un estado, la lista). Sin él es solo que
// una descarga avanza: se avisa aparte y como mucho cada `m_progressMs`.
void ModelLibrary::changed(bool force) {
    if (force) {
        m_lastProgress.restart();
        emit catalogChanged();
        emit progressChanged();
        return;
    }
    if (m_lastProgress.elapsed() >= m_progressMs) {
        m_lastProgress.restart();
        emit progressChanged();
    } else if (!m_progressPending) {
        m_progressPending = true;
        QTimer::singleShot(m_progressMs, this, [this] {
            m_progressPending = false;
            m_lastProgress.restart();
            emit progressChanged();
        });
    }
}

}
