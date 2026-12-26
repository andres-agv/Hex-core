// Lo que anuncia un modelo de imagen o de video, leído y acotado: puede venir del
// motor de otro equipo, así que ningún número se usa tal cual llega.
#include "hexcore/runtime_client.hpp"

#include <algorithm>
#include <cmath>

namespace hexcore {

namespace {
constexpr int kMaxFrames = 1 << 14;
constexpr int kMaxResolutions = 8;
constexpr qint64 kMinPixels = 64 * 64;
constexpr qint64 kMaxPixels = qint64(8192) * 8192;
constexpr int kMostLoras = 16;

// Un motor que solo dice su tamaño de entrada y su máximo de píxeles: las
// calidades de siempre que caben, y la de entrada con sus píxeles justos.
void standardResolutions(const QJsonObject& video, VideoInfo* info) {
    const qint64 width = qBound(0, video.value(QStringLiteral("default_width")).toInt(), 8192);
    const qint64 height = qBound(0, video.value(QStringLiteral("default_height")).toInt(), 8192);
    const qint64 most = qMin(video.value(QStringLiteral("max_pixels")).toInteger(width * height), kMaxPixels);
    const auto name = [](qint64 side) { return QStringLiteral("%1p").arg(side); };
    const bool known = width * height >= kMinPixels && width * height <= most;
    const QString first = known ? name(qMin(width, height)) : QString();
    for (const VideoInfo::Resolution& one : {VideoInfo::Resolution{name(480), 832 * 480}, {name(720), 1280 * 720},
                                             {name(1080), 1920 * 1080}, {name(1440), 2560 * 1440}, {name(2160), 3840 * 2160}})
        if (one.pixels <= most && one.name != first)
            info->resolutions.append(one);
    if (known)
        info->resolutions.append({first, width * height});
    std::sort(info->resolutions.begin(), info->resolutions.end(),
              [](const auto& a, const auto& b) { return a.pixels < b.pixels; });
    info->defaultResolution = first;
}
}

ImageInfo ImageInfo::fromAnnouncement(const QJsonObject& image) {
    ImageInfo info;
    info.defaultWidth = image.value(QStringLiteral("default_width")).toInt(1024);
    info.defaultHeight = image.value(QStringLiteral("default_height")).toInt(1024);
    info.sizeMultiple = qBound(1, image.value(QStringLiteral("size_multiple")).toInt(16), 256);
    info.maxPixels = qBound(qint64(0), image.value(QStringLiteral("max_pixels")).toInteger(4194304), kMaxPixels);
    info.nativePixels = qBound(qint64(0), image.value(QStringLiteral("native_pixels")).toInteger(0), kMaxPixels);
    info.defaultSteps = qBound(0, image.value(QStringLiteral("default_steps")).toInt(), 1000);
    info.stepsFixed = image.value(QStringLiteral("steps_fixed")).toBool();
    info.references = image.value(QStringLiteral("references")).toBool();
    info.alpha = image.value(QStringLiteral("alpha")).toBool();
    return info;
}

VideoInfo VideoInfo::fromAnnouncement(const QJsonObject& video) {
    VideoInfo info;
    info.sizeMultiple = qBound(1, video.value(QStringLiteral("size_multiple")).toInt(info.sizeMultiple), 256);
    for (const QJsonValue& value : video.value(QStringLiteral("resolutions")).toArray()) {
        const QJsonObject entry = value.toObject();
        const QString name = entry.value(QStringLiteral("name")).toString().simplified().left(16);
        const qint64 pixels = entry.value(QStringLiteral("pixels")).toInteger();
        if (!name.isEmpty() && pixels >= kMinPixels && pixels <= kMaxPixels && info.resolutions.size() < kMaxResolutions)
            info.resolutions.append({name, pixels});
    }
    info.defaultResolution = video.value(QStringLiteral("default_resolution")).toString();
    if (info.resolutions.isEmpty())
        standardResolutions(video, &info);
    // La de entrada tiene que ser una de las que hay.
    info.defaultResolution = info.resolution(info.defaultResolution).name;
    info.fps = qBound(1, video.value(QStringLiteral("fps")).toInt(info.fps), 240);
    info.minSize = qBound(16, video.value(QStringLiteral("min_size")).toInt(info.minSize), 1024);
    // Los fotogramas, como `frames` {min, max, step, default} o sueltos: hasta
    // `max_frames`, un múltiplo de `frames_multiple` más uno.
    QJsonObject frames = video.value(QStringLiteral("frames")).toObject();
    if (frames.isEmpty()) {
        const int step = qBound(1, video.value(QStringLiteral("frames_multiple")).toInt(1), kMaxFrames);
        frames = {{QStringLiteral("min"), step + 1}, {QStringLiteral("step"), step},
                  {QStringLiteral("max"), video.value(QStringLiteral("max_frames"))},
                  {QStringLiteral("default"), video.value(QStringLiteral("default_frames"))}};
    }
    info.minFrames = qBound(1, frames.value(QStringLiteral("min")).toInt(1), kMaxFrames);
    info.maxFrames = qBound(info.minFrames, frames.value(QStringLiteral("max")).toInt(info.minFrames), kMaxFrames);
    info.frameStep = qBound(1, frames.value(QStringLiteral("step")).toInt(1), kMaxFrames);
    info.defaultFrames = qBound(info.minFrames, frames.value(QStringLiteral("default")).toInt(info.maxFrames),
                                info.maxFrames);
    info.defaultSteps = qBound(0, video.value(QStringLiteral("default_steps")).toInt(), 1000);
    info.stepsFixed = video.value(QStringLiteral("steps_fixed")).toBool();
    const QJsonObject guidance = video.value(QStringLiteral("guidance")).toObject();
    if (!guidance.isEmpty()) {
        info.minGuidance = qBound(0.0, guidance.value(QStringLiteral("min")).toDouble(1), 100.0);
        info.maxGuidance = qBound(info.minGuidance, guidance.value(QStringLiteral("max")).toDouble(10), 100.0);
        info.guidance = qBound(info.minGuidance, guidance.value(QStringLiteral("default")).toDouble(info.minGuidance),
                               info.maxGuidance);
    }
    info.negativePrompt = video.value(QStringLiteral("negative_prompt")).toBool();
    info.photoRequired = video.value(QStringLiteral("photo_required")).toBool();
    info.firstFrame = info.photoRequired || video.value(QStringLiteral("first_frame")).toBool();
    info.lastFrame = video.value(QStringLiteral("last_frame")).toBool();
    info.references = qBound(0, video.value(QStringLiteral("references")).toInt(), 16);
    if (video.value(QStringLiteral("loras")).toBool())
        info.maxLoras = qBound(1, video.value(QStringLiteral("max_loras")).toInt(1), kMostLoras);
    return info;
}

int VideoInfo::framesFor(double seconds) const {
    const double wanted = qBound<double>(minFrames, seconds * fps, maxFrames);
    const int steps = int(std::lround((wanted - minFrames) / frameStep));
    const int most = (maxFrames - minFrames) / frameStep;
    return minFrames + qMin(steps, most) * frameStep;
}

VideoInfo::Resolution VideoInfo::resolution(const QString& name) const {
    for (const Resolution& one : resolutions)
        if (one.name == name)
            return one;
    if (name != defaultResolution)
        for (const Resolution& one : resolutions)
            if (one.name == defaultResolution)
                return one;
    return resolutions.value(0);
}

}
