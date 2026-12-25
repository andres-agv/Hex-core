#include "hexcore/studio/studio_types.hpp"

#include <QJsonArray>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace hexcore::studio {

namespace {
const char* const kStates[] = {"pending", "running", "done", "failed", "stopped"};
// Lo que pinta un modelo de imagen en cada calidad, antes de sus límites.
constexpr qint64 kStandard = 1048576;
}

QString stateName(Result::State state) {
    return QString::fromLatin1(kStates[int(state)]);
}

Result::State stateOf(const QString& name) {
    for (size_t i = 0; i < std::size(kStates); ++i)
        if (name == QLatin1String(kStates[i]))
            return Result::State(i);
    return Result::State::Failed;
}

QJsonObject Form::toJson() const {
    QJsonObject json{{QStringLiteral("prompt"), prompt}};
    const auto text = [&json](const char* key, const QString& value) {
        if (!value.isEmpty())
            json.insert(QLatin1String(key), value);
    };
    text("negative", negativePrompt);
    text("aspect", aspect);
    text("resolution", resolution);
    text("firstFrame", firstFrame);
    text("lastFrame", lastFrame);
    if (seconds > 0)
        json.insert(QStringLiteral("seconds"), seconds);
    if (steps > 0)
        json.insert(QStringLiteral("steps"), steps);
    if (guidance >= 0)
        json.insert(QStringLiteral("guidance"), guidance);
    // Como texto: una semilla de 64 bits no cabe entera en un número de JSON.
    if (seed >= 0)
        json.insert(QStringLiteral("seed"), QString::number(seed));
    if (transparent)
        json.insert(QStringLiteral("transparent"), true);
    if (!references.isEmpty())
        json.insert(QStringLiteral("references"), QJsonArray::fromStringList(references));
    return json;
}

Form Form::fromJson(const QJsonObject& json) {
    Form form;
    form.prompt = json.value(QStringLiteral("prompt")).toString().trimmed();
    form.negativePrompt = json.value(QStringLiteral("negative")).toString().trimmed();
    form.aspect = json.value(QStringLiteral("aspect")).toString();
    form.resolution = json.value(QStringLiteral("resolution")).toString();
    form.firstFrame = json.value(QStringLiteral("firstFrame")).toString();
    form.lastFrame = json.value(QStringLiteral("lastFrame")).toString();
    form.seconds = qBound(0.0, json.value(QStringLiteral("seconds")).toDouble(), 600.0);
    form.steps = qBound(0, json.value(QStringLiteral("steps")).toInt(), 1000);
    form.guidance = json.value(QStringLiteral("guidance")).toDouble(-1);
    const QJsonValue seed = json.value(QStringLiteral("seed"));
    bool number = false;
    const qint64 value = seed.isDouble() ? seed.toInteger(-1) : seed.toString().toLongLong(&number);
    form.seed = seed.isDouble() || number ? qMax<qint64>(-1, value) : -1;
    form.transparent = json.value(QStringLiteral("transparent")).toBool();
    for (const QJsonValue& one : json.value(QStringLiteral("references")).toArray())
        if (!one.toString().isEmpty())
            form.references.append(one.toString());
    return form;
}

QStringList Form::inputs() const {
    QStringList out = references;
    for (const QString& one : {firstFrame, lastFrame})
        if (!one.isEmpty())
            out.append(one);
    return out;
}

double ratioOf(const QString& aspect) {
    const QStringList sides = aspect.split(QLatin1Char(':'));
    const double width = sides.value(0).toDouble(), height = sides.value(1).toDouble();
    const double ratio = width > 0 && height > 0 ? width / height : 0;
    return ratio >= 0.2 && ratio <= 5 ? ratio : 0;
}

QSize sizeFor(double ratio, qint64 pixels, int multiple, int least) {
    multiple = qMax(1, multiple);
    least = (qMax(least, 1) + multiple - 1) / multiple * multiple;
    const double width = std::sqrt(double(pixels) * ratio), height = std::sqrt(double(pixels) / ratio);
    const int across = qMax(least, int(width) / multiple * multiple);
    const int down = qMax(least, int(height) / multiple * multiple);
    // Redondeando cada lado hacia abajo o hacia arriba, el que mejor guarda la
    // forma y los píxeles sin pasarse: 832x480 y 1280x704 en Wan.
    QSize best(across, down);
    double bestScore = std::numeric_limits<double>::max();
    for (const int w : {across, across + multiple})
        for (const int h : {down, down + multiple}) {
            if (qint64(w) * h > pixels)
                continue;
            const double score = std::abs(std::log(double(w) / h / ratio)) + std::log(double(pixels) / (double(w) * h));
            if (score < bestScore) {
                bestScore = score;
                best = QSize(w, h);
            }
        }
    return best;
}

namespace {
double wantedRatio(const Form& form, const QSize& picture, double fallback) {
    if (const double ratio = ratioOf(form.aspect); ratio > 0)
        return ratio;
    return picture.isEmpty() ? fallback : qBound(0.2, double(picture.width()) / picture.height(), 5.0);
}
}

QSize imageSizeFor(const Form& form, const ImageInfo& caps, const QSize& picture) {
    // Sin una imagen de partida, no más de lo que el modelo pinta de una vez:
    // más grande, repite el motivo.
    const qint64 most = caps.maxPixels > 0 ? caps.maxPixels : 4 * kStandard;
    const qint64 fresh = qMin(most, caps.nativePixels > 0 ? caps.nativePixels : 2 * kStandard);
    const qint64 room = form.references.isEmpty() ? fresh : most;
    qint64 pixels = kStandard;
    if (form.resolution == QLatin1String("low"))
        pixels = kStandard / 2;
    else if (form.resolution == QLatin1String("high"))
        pixels = 2 * kStandard;
    else if (form.resolution == QLatin1String("max"))
        pixels = room;
    return sizeFor(wantedRatio(form, picture, 1.0), qMin(pixels, room), caps.sizeMultiple, 256);
}

QSize videoSizeFor(const Form& form, const VideoInfo& caps, const QSize& picture) {
    const qint64 pixels = caps.resolution(form.resolution).pixels;
    return sizeFor(wantedRatio(form, picture, 16.0 / 9.0), pixels > 0 ? pixels : 399360, caps.sizeMultiple, 128);
}

}
