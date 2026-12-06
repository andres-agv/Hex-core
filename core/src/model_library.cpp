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

QString variantKey(const CatalogModel& model, const CatalogVariant& variant) {
    return variant.id.isEmpty() ? model.id : model.id + QLatin1Char('/') + variant.id;
}

QString shortQuantization(const QString& text) {
    // hq8k → hq8; hq44, hq54, hq52 → hq4, hq5 (la segunda cifra es la versión).
    static const QRegularExpression step(QStringLiteral("\\bhq([0-9])(?:k|[0-9])?\\b"),
                                         QRegularExpression::CaseInsensitiveOption);
    QString out = text;
    out.replace(step, QStringLiteral("hq\\1"));
    return out;
}

int recommendedVariant(const CatalogModel& model, qint64 vramBytes, bool* fits) {
    if (fits)
        *fits = false;
    if (vramBytes <= 0)
        return -1;
    const double have = double(vramBytes) / (1024.0 * 1024 * 1024) + 0.5;
    int best = -1;
    int smallest = -1;
    for (int i = 0; i < model.variants.size(); ++i) {
        const double need = model.variants[i].vramGb;
        if (need <= 0)
            continue;
        if (smallest < 0 || need < model.variants[smallest].vramGb)
            smallest = i;
        if (need <= have && (best < 0 || need > model.variants[best].vramGb))
            best = i;
    }
    if (best >= 0) {
        if (fits)
            *fits = true;
        return best;
    }
    return smallest;
}

namespace {

// Los datos de un fichero, de una variante o del propio modelo. Vacío si están mal.
bool readFile(const QJsonObject& entry, const QUrl& base, CatalogVariant& variant) {
    static const QRegularExpression hex64(QStringLiteral("^[0-9a-f]{64}$"));
    variant.file = text(entry.value(QLatin1String("file")));
    variant.size = entry.value(QLatin1String("size")).toInteger();
    variant.sha256 = text(entry.value(QLatin1String("sha256"))).toLower().toLatin1();
    const QString url = text(entry.value(QLatin1String("url")));
    variant.url = base.resolved(QUrl(url.isEmpty() ? variant.file : url));
    const bool web = variant.url.scheme() == QLatin1String("https") || variant.url.scheme() == QLatin1String("http")
                     || variant.url.isLocalFile();
    return isModelFileName(variant.file) && variant.size > 0
           && hex64.match(QString::fromLatin1(variant.sha256)).hasMatch() && variant.url.isValid() && web;
}

void readText(const QJsonValue& value, QString& en, QString& es) {
    en = value.isString() ? text(value) : text(value.toObject().value(QLatin1String("en")));
    es = value.isString() ? text(value) : text(value.toObject().value(QLatin1String("es")));
}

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
    QStringList files;   // un fichero no puede ser de dos variantes
    // Primero los de texto y luego los de imagen, que los Hex-core viejos no ven.
    QList<QPair<QJsonValue, QString>> entries;
    for (const QJsonValue& value : root.value(QLatin1String("models")).toArray())
        entries.append({value, QStringLiteral("text")});
    for (const QJsonValue& value : root.value(QLatin1String("image_models")).toArray())
        entries.append({value, QStringLiteral("image")});
    for (const auto& [value, kind] : std::as_const(entries)) {
        const QJsonObject entry = value.toObject();
        CatalogModel model;
        model.kind = kind;
        model.id = text(entry.value(QLatin1String("id")));
        model.name = text(entry.value(QLatin1String("name")));
        model.family = text(entry.value(QLatin1String("family")));
        readText(entry.value(QLatin1String("about")), model.aboutEn, model.aboutEs);
        model.parameters = text(entry.value(QLatin1String("parameters")));
        model.vision = entry.value(QLatin1String("vision")).toBool();
        model.tools = entry.value(QLatin1String("tools")).toBool();
        model.thinking = entry.value(QLatin1String("thinking")).toBool();
        // Ver imágenes, usar herramientas o pensar es cosa de los de chat.
        if (kind == QLatin1String("image"))
            model.vision = model.tools = model.thinking = false;
        if (model.id.isEmpty() || model.id.contains(QLatin1Char('/')) || ids.contains(model.id)
            || model.name.isEmpty()) {
            ++bad;
            continue;
        }
        // Lo del modelo vale de entrada para cada variante.
        CatalogVariant common;
        common.quantization = shortQuantization(text(entry.value(QLatin1String("quantization"))));
        common.recipe = shortQuantization(text(entry.value(QLatin1String("recipe"))));
        common.vramGb = qMax(0.0, entry.value(QLatin1String("vram_gb")).toDouble());
        common.memoryGb = qMax(0.0, entry.value(QLatin1String("memory_gb")).toDouble());
        common.minEngine = text(entry.value(QLatin1String("min_engine")));
        QStringList mine = files;
        if (entry.contains(QLatin1String("variants"))) {
            // Con variantes, el fichero de arriba (si lo hay) es para los Hex-core
            // que no las conocen; aquí no cuenta.
            QStringList variantIds;
            for (const QJsonValue& item : entry.value(QLatin1String("variants")).toArray()) {
                const QJsonObject v = item.toObject();
                CatalogVariant variant = common;
                variant.id = text(v.value(QLatin1String("id")));
                readText(v.value(QLatin1String("name")), variant.nameEn, variant.nameEs);
                if (v.contains(QLatin1String("quantization")))
                    variant.quantization = shortQuantization(text(v.value(QLatin1String("quantization"))));
                if (v.contains(QLatin1String("recipe")))
                    variant.recipe = shortQuantization(text(v.value(QLatin1String("recipe"))));
                if (v.contains(QLatin1String("vram_gb")))
                    variant.vramGb = qMax(0.0, v.value(QLatin1String("vram_gb")).toDouble());
                if (v.contains(QLatin1String("memory_gb")))
                    variant.memoryGb = qMax(0.0, v.value(QLatin1String("memory_gb")).toDouble());
                if (v.contains(QLatin1String("min_engine")))
                    variant.minEngine = text(v.value(QLatin1String("min_engine")));
                if (variant.nameEn.isEmpty())
                    variant.nameEn = variant.nameEs.isEmpty() ? variant.quantization : variant.nameEs;
                if (variant.nameEs.isEmpty())
                    variant.nameEs = variant.nameEn;
                if (variant.id.isEmpty() || variant.id.contains(QLatin1Char('/')) || variantIds.contains(variant.id)
                    || variant.nameEn.isEmpty() || !readFile(v, base, variant)
                    || mine.contains(variant.file, Qt::CaseInsensitive)) {
                    ++bad;
                    continue;
                }
                variantIds.append(variant.id);
                mine.append(variant.file);
                model.variants.append(variant);
            }
            if (model.variants.isEmpty()) {
                ++bad;
                continue;
            }
        } else {
            CatalogVariant only = common;
            if (!readFile(entry, base, only) || mine.contains(only.file, Qt::CaseInsensitive)) {
                ++bad;
                continue;
            }
            mine.append(only.file);
            model.variants.append(only);
        }
        files = mine;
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
            // El nombre del catálogo y, si el modelo tiene varias, el de la variante.
            QString catalogName;
            QString variantEn;
            QString variantEs;
            QString kind;
            for (const CatalogModel& model : std::as_const(m_models))
                for (const CatalogVariant& variant : model.variants)
                    if (variant.file == info.fileName()) {
                        catalogName = model.name;
                        kind = model.kind;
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
                                    {QStringLiteral("kind"), kind}});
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

QString ModelLibrary::kindOf(const QString& path) const {
    const QString file = QFileInfo(QDir::fromNativeSeparators(path.trimmed())).fileName();
    if (file.isEmpty())
        return {};
    for (const CatalogModel& model : m_models)
        for (const CatalogVariant& variant : model.variants)
            if (variant.file.compare(file, Qt::CaseInsensitive) == 0)
                return model.kind;
    return {};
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
    const CatalogVariant* model = find(key);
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
    const CatalogVariant* model = find(key);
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
    m_jobs.remove(key);
    refreshInstalled();
    changed(true);
    emit downloaded(key, QDir::toNativeSeparators(target));
}

void ModelLibrary::fail(Job& job, const QString& error, bool keepPart) {
    stop(job);
    if (!keepPart) {
        if (const CatalogVariant* model = find(job.key))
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
    if (const auto job = m_jobs.value(key))
        stop(*job);
    m_jobs.remove(key);
    if (const CatalogVariant* model = find(key))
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
