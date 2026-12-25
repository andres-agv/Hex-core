// El catálogo de modelos (catalog.json): leerlo y lo que se deduce de él sin
// la biblioteca (claves, escalones, la variante que conviene). Partido de
// model_library.cpp, que se queda con la carpeta y las descargas.
#include "hexcore/model_library.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace hexcore {

namespace {


QString text(const QJsonValue& value) {
    return value.isString() ? value.toString().trimmed() : QString();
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
    // Primero los de texto y luego los de imagen y los de video, que los Hex-core viejos no ven.
    QList<QPair<QJsonValue, QString>> entries;
    for (const QJsonValue& value : root.value(QLatin1String("models")).toArray())
        entries.append({value, QStringLiteral("text")});
    for (const QJsonValue& value : root.value(QLatin1String("image_models")).toArray())
        entries.append({value, QStringLiteral("image")});
    for (const QJsonValue& value : root.value(QLatin1String("video_models")).toArray())
        entries.append({value, QStringLiteral("video")});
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
        model.imageChat = entry.value(QLatin1String("image_chat")).toBool(true);
        model.agent = AgentProfile::fromJson(entry.value(QLatin1String("agent")));
        // Ver imágenes, usar herramientas o pensar es cosa de los de chat.
        if (kind != QLatin1String("text")) {
            model.vision = model.tools = model.thinking = false;
            model.agent = {};
        }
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

}
