// Lo que anuncia un modelo de imagen o de video, leído y acotado: puede venir del
// motor de otro equipo, así que ningún número se usa tal cual llega.
#include "hexcore/runtime_client.hpp"

#include <cmath>

namespace hexcore {

namespace {
constexpr int kMaxFrames = 1 << 14;
constexpr int kMaxResolutions = 8;
constexpr qint64 kMinPixels = 64 * 64;
constexpr qint64 kMaxPixels = qint64(8192) * 8192;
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
    // La de entrada tiene que ser una de las que hay.
    info.defaultResolution = info.resolution(info.defaultResolution).name;
    info.fps = qBound(1, video.value(QStringLiteral("fps")).toInt(info.fps), 240);
    const QJsonObject frames = video.value(QStringLiteral("frames")).toObject();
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
    info.firstFrame = video.value(QStringLiteral("first_frame")).toBool();
    info.lastFrame = video.value(QStringLiteral("last_frame")).toBool();
    info.references = qBound(0, video.value(QStringLiteral("references")).toInt(), 16);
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
