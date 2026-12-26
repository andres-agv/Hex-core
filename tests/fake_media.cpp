#include "fake_media.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <iostream>
#include <string>

namespace {

enum class Wait { Cancelled, GoOn, Quit };

// Un prompt «lento»: no sigue hasta la petición siguiente, y si es cancelarlo, acaba ahí.
Wait waitForCancel(const QString& id) {
    QJsonObject next;
    if (!readRequest(next) || next.value("type").toString() == "shutdown")
        return Wait::Quit;
    const bool mine = next.value("type").toString() == "cancel" && next.value("target").toString() == id;
    emitEvent({{"type", "result"}, {"request_id", next.value("request_id")}, {"ok", mine}, {"model_state", state()}});
    if (!mine)
        return Wait::GoOn;
    emitEvent({{"type", "error"}, {"request_id", id}, {"code", "cancelled"},
               {"message", "cancelada"}, {"model_state", state()}});
    return Wait::Cancelled;
}

bool refuse(const QString& id, const char* code, const char* why) {
    emitEvent({{"type", "error"}, {"request_id", id}, {"code", code}, {"message", why}, {"model_state", state()}});
    return true;
}

}

FakeMedia::FakeMedia(const QString& path) {
    const auto has = [&path](const char* name) { return path.contains(QLatin1String(name), Qt::CaseInsensitive); };
    m_alpha = has("alpha-image");
    m_qwen = has("qwen-image");
    m_image = m_alpha || m_qwen || has("flux");
    m_video = !m_image && has("wan2");
    m_photoToVideo = m_video && has("-i2v");
    m_textToVideo = m_photoToVideo || (m_video && has("t2v"));
}

QJsonObject FakeMedia::announcement() const {
    // Tal cual lo anuncia el motor con Wan 2.2 T2V-A14B o I2V-A14B (tools/RUNTIME_PROTOCOL.md).
    if (m_textToVideo)
        return {{"kind", "video"}, {"architecture", "wan22"}, {"max_seq_len", 0},
                {"video", QJsonObject{{"default_width", 832}, {"default_height", 480}, {"default_frames", 81},
                                      {"fps", 16}, {"size_multiple", 16}, {"min_size", 192}, {"max_pixels", 921600},
                                      {"frames_multiple", 4}, {"max_frames", 81}, {"default_steps", 4},
                                      {"steps_fixed", true}, {"references", m_photoToVideo}, {"photo_required", m_photoToVideo},
                                      {"loras", true}, {"max_loras", 8}}}};
    // Uno que además sabe partir de una imagen y al que se le ajusta más.
    if (m_video)
        return {{"kind", "video"}, {"architecture", "wan22"}, {"max_seq_len", 0},
                {"video", QJsonObject{{"size_multiple", 32},
                                      {"resolutions", QJsonArray{QJsonObject{{"name", "480p"}, {"pixels", 399360}},
                                                                 QJsonObject{{"name", "720p"}, {"pixels", 901120}}}},
                                      {"default_resolution", "720p"}, {"fps", 24},
                                      {"frames", QJsonObject{{"min", 17}, {"max", 121}, {"step", 4}, {"default", 121}}},
                                      {"default_steps", 50}, {"steps_fixed", false},
                                      {"guidance", QJsonObject{{"default", 5.0}, {"min", 1.0}, {"max", 10.0}}},
                                      {"negative_prompt", true}, {"first_frame", true}, {"last_frame", false},
                                      {"references", 0}, {"format", "mp4"}}}};
    QJsonObject image{{"default_width", 1024}, {"default_height", 1024}, {"size_multiple", 16},
                      {"max_pixels", 4194304}, {"default_steps", 4}, {"steps_fixed", false},
                      {"references", !m_qwen}, {"alpha", m_alpha}};
    if (m_qwen)
        image.insert("native_pixels", 1638400);
    return {{"kind", "image"}, {"architecture", "flux2"}, {"image", image}};
}

bool FakeMedia::answer(const QJsonObject& request) const {
    if (request.value("type").toString() != QLatin1String("video"))
        return image(request);
    return m_textToVideo ? textToVideo(request) : video(request);
}

bool FakeMedia::image(const QJsonObject& request) const {
    const QString id = request.value("request_id").toString();
    const QString prompt = request.value("prompt").toString();
    const int width = request.value("width").toInt(1024), height = request.value("height").toInt(1024);
    if (!m_image) {
        emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_type"},
                   {"message", "este modelo no hace imágenes"}, {"model_state", state()}});
        return true;
    }
    if (prompt.trimmed().isEmpty() || width < 256 || height < 256 || width % 16 || height % 16) {
        emitEvent({{"type", "error"}, {"request_id", id}, {"code", prompt.trimmed().isEmpty() ? "bad_request" : "invalid_size"},
                   {"message", "petición de imagen no válida"}, {"model_state", state()}});
        return true;
    }
    const QJsonArray attachmentIds = request.value("attachment_ids").toArray();
    bool unknown = false;
    for (const QJsonValue& a : attachmentIds)
        unknown = unknown || !g_attachments.contains(a.toString());
    if (unknown) {
        emitEvent({{"type", "error"}, {"request_id", id}, {"code", "unknown_attachment"},
                   {"message", "adjunto inexistente o ya consumido"}, {"model_state", state()}});
        return true;
    }
    // Un motor roto o falso: dice que vienen 8 GiB y no manda nada.
    if (prompt.contains(QLatin1String("enorme"))) {
        emitEvent({{"type", "image_result"}, {"request_id", id}, {"width", width}, {"height", height},
                   {"kind", "rgb8"}, {"stride", width * 3}, {"bytes", qint64(8) << 30}});
        return true;
    }
    // "tarjeta de 8 gigas": como una de 8 GB, no pasa de 2,5 MP.
    if (prompt.contains(QLatin1String("sin vram")) ||
        (prompt.contains(QLatin1String("tarjeta de 8 gigas")) && qint64(width) * height > 2500000) ||
        (prompt.contains(QLatin1String("tarjeta de 2 gigas")) && qint64(width) * height > 600000)) {
        emitEvent({{"type", "error"}, {"request_id", id}, {"code", "insufficient_vram"},
                   {"message", "no cabe: faltan 900 MiB de VRAM"}, {"model_state", state()}});
        return true;
    }
    const int steps = request.value("steps").toInt(4) > 0 ? request.value("steps").toInt(4) : 4;
    emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", "encode"}, {"step", 0}, {"steps", steps}});
    if (prompt.contains(QLatin1String("lento"))) {
        const Wait wait = waitForCancel(id);
        if (wait != Wait::GoOn)
            return wait == Wait::Cancelled;
    }
    for (int step = 1; step <= steps; ++step)
        emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", "denoise"}, {"step", step}, {"steps", steps}});
    emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", "decode"}, {"step", steps}, {"steps", steps}});
    bool alphaReference = false;
    for (const QJsonValue& a : attachmentIds)
        alphaReference = alphaReference || g_attachments.take(a.toString()).endsWith(QLatin1String(" alfa"));
    const uint hash = qHash(prompt);
    const char r = attachmentIds.isEmpty() ? char(hash & 0xff) : char(0xff);
    // Con una referencia con alfa, el verde a 0x77 (para verlo en las pruebas).
    const char g = alphaReference ? char(0x77) : char((hash >> 8) & 0xff), b = char((hash >> 16) & 0xff);
    // Con `alpha`, RGBA; si el prompt pide "transparent", la mitad izquierda, vacía.
    const bool alpha = m_alpha && request.value("alpha").toBool();
    const bool clear = alpha && (prompt.contains(QLatin1String("transparent")) || alphaReference);
    const int channels = alpha ? 4 : 3;
    std::string pixels(size_t(width) * height * channels, '\0');
    for (size_t i = 0; i < pixels.size(); i += channels) {
        pixels[i] = r;
        pixels[i + 1] = g;
        pixels[i + 2] = b;
        if (alpha)
            pixels[i + 3] = clear && (i / channels) % width < size_t(width / 2) ? char(0) : char(0xff);
    }
    const QJsonValue seed = request.contains("seed") ? request.value("seed") : QJsonValue(42);
    emitEvent({{"type", "image_result"}, {"request_id", id}, {"width", width}, {"height", height},
               {"kind", alpha ? "rgba8" : "rgb8"}, {"stride", width * channels},
               {"bytes", qint64(pixels.size())}, {"transparent", clear},
               {"seed", seed}, {"steps", steps}, {"references", int(attachmentIds.size())},
               {"timings", QJsonObject{{"encode_ms", 10}, {"reference_ms", 0}, {"denoise_ms", 100},
                                       {"decode_ms", 20}, {"total_ms", 1500}}},
               {"loads", 1}, {"spilled_mib", prompt.contains(QLatin1String("derrame")) ? 512 : 0}});
    std::cout.write(pixels.data(), std::streamsize(pixels.size()));
    std::cout << "\n" << std::flush;
    return true;
}

bool FakeMedia::video(const QJsonObject& request) const {
    const QString id = request.value("request_id").toString();
    const QString prompt = request.value("prompt").toString();
    const int width = request.value("width").toInt(1280), height = request.value("height").toInt(704);
    const int frames = request.value("frames").toInt(121);
    if (!m_video)
        return refuse(id, "unknown_type", "este modelo no hace videos");
    if (prompt.trimmed().isEmpty())
        return refuse(id, "bad_request", "falta el prompt");
    if (width < 128 || height < 128 || width % 32 || height % 32)
        return refuse(id, "invalid_size", "tamaño no válido");
    if (frames < 17 || frames > 121 || (frames - 1) % 4)
        return refuse(id, "invalid_frames", "número de fotogramas no válido");
    const QString first = request.value("first_frame").toString();
    if (!first.isEmpty() && !g_attachments.contains(first))
        return refuse(id, "unknown_attachment", "adjunto inexistente o ya consumido");
    if (prompt.contains(QLatin1String("sin vram")))
        return refuse(id, "insufficient_vram", "no cabe: faltan 900 MiB de VRAM");
    if (prompt.contains(QLatin1String("se rompe")))
        return refuse(id, "video_failed", "el decodificador falló");
    QJsonObject result{{"type", "video_result"}, {"request_id", id}, {"format", "mp4"}, {"codec", "h264"},
                       {"width", width}, {"height", height}, {"frames", frames}, {"fps", 24}};
    // Un motor roto o falso: dice que vienen 8 GiB y no manda nada.
    if (prompt.contains(QLatin1String("enorme"))) {
        result.insert("bytes", qint64(8) << 30);
        emitEvent(result);
        return true;
    }
    const int steps = request.value("steps").toInt() > 0 ? request.value("steps").toInt() : 50;
    const auto progress = [&](const char* phase, int step) {
        emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", phase}, {"step", step}, {"steps", steps}});
    };
    progress("encode", 0);
    if (prompt.contains(QLatin1String("se muere")))
        return false;
    if (prompt.contains(QLatin1String("lento"))) {
        progress("denoise", 1);
        const Wait wait = waitForCancel(id);
        if (wait != Wait::GoOn)
            return wait == Wait::Cancelled;
    }
    for (int step = 1; step <= steps; ++step)
        progress("denoise", step);
    progress("decode", steps);
    progress("mux", steps);
    QJsonObject received = request;
    if (!first.isEmpty())
        received.insert("first_frame", g_attachments.take(first));
    QByteArray bytes("\0\0\0\x18" "ftypmp42", 12);
    bytes += QJsonDocument(received).toJson(QJsonDocument::Compact);
    QFile real(qEnvironmentVariable("HEXCORE_FAKE_VIDEO"));
    if (!real.fileName().isEmpty() && real.open(QIODevice::ReadOnly))
        bytes = real.readAll();
    result.insert("seed", request.contains("seed") ? request.value("seed") : QJsonValue(42));
    result.insert("steps", steps);
    result.insert("bytes", qint64(bytes.size()));
    result.insert("timings", QJsonObject{{"encode_ms", 10}, {"denoise_ms", 100}, {"decode_ms", 20}, {"total_ms", 1500}});
    result.insert("spilled_mib", 0);
    emitEvent(result);
    std::cout.write(bytes.constData(), std::streamsize(bytes.size()));
    std::cout << "\n" << std::flush;
    return true;
}

bool FakeMedia::textToVideo(const QJsonObject& request) const {
    const QString id = request.value("request_id").toString();
    const QString prompt = request.value("prompt").toString();
    const int width = request.value("width").toInt(832), height = request.value("height").toInt(480);
    const int frames = request.value("frames").toInt(81);
    if (prompt.trimmed().isEmpty())
        return refuse(id, "invalid_request", "falta `prompt`");
    const QJsonArray photos = request.value("attachment_ids").toArray();
    if (m_photoToVideo && photos.size() != 1)
        return refuse(id, "photo_required", "este modelo parte de una foto");
    if (m_photoToVideo && !g_attachments.contains(photos[0].toString()))
        return refuse(id, "unknown_attachment", "adjunto inexistente o ya consumido");
    if (!m_photoToVideo && !photos.isEmpty())
        return refuse(id, "references_unsupported", "este modelo solo genera desde texto: no admite fotos");
    if (width % 16 || height % 16 || width < 192 || height < 192 || width * height > 921600 || (frames - 1) % 4 ||
        frames < 5 || frames > 81)
        return refuse(id, "invalid_size", "tamaño no válido");
    if (request.value("seed").toDouble(0) > 9007199254740991.0)
        return refuse(id, "invalid_request", "`seed` no es un entero válido");
    if (prompt.contains(QLatin1String("sin ram")))
        return refuse(id, "insufficient_ram", "no hay RAM");
    const QJsonArray loras = request.value("loras").toArray();
    for (const QJsonValue& lora : loras)
        if (lora["high"].toString().isEmpty() || lora["high"].toString().contains(QLatin1String("mala")))
            return refuse(id, "invalid_lora", "es de otro modelo");
    const auto progress = [&](const char* phase, int step, double fraction) {
        emitEvent({{"type", "progress"}, {"request_id", id}, {"phase", phase}, {"step", step}, {"steps", 4},
                   {"fraction", fraction}});
    };
    if (m_photoToVideo)
        progress("photo", 0, 1);
    progress("encode", 1, 1);
    progress("load", 0, 0.5);
    for (int block = 1; block <= 160; ++block) {
        // El segundo modelo se lee a mitad, y los pasos se cuentan al acabarlos.
        if (block == 81)
            progress("load", 0, 0.5);
        progress("denoise", block / 40, block / 160.0);
        if (block == 100 && prompt.contains(QLatin1String("lento"))) {
            const Wait wait = waitForCancel(id);
            if (wait != Wait::GoOn)
                return wait == Wait::Cancelled;
        }
    }
    progress("decode", 0, 0.5);
    progress("decode", 0, 1);
    QByteArray bytes("\0\0\0\x18" "ftypmp42", 12);
    QJsonObject received = request;
    if (m_photoToVideo)
        received.insert("photo", g_attachments.take(photos[0].toString()));
    bytes += QJsonDocument(received).toJson(QJsonDocument::Compact);
    QFile real(qEnvironmentVariable("HEXCORE_FAKE_VIDEO"));
    if (!real.fileName().isEmpty() && real.open(QIODevice::ReadOnly))
        bytes = real.readAll();
    emitEvent({{"type", "video_result"}, {"request_id", id}, {"kind", "mp4"}, {"width", width}, {"height", height},
               {"frames", frames}, {"fps", 16}, {"bytes", qint64(bytes.size())}, {"seed", request.value("seed")},
               {"steps", 4}, {"loras", int(loras.size())},
               {"timings", QJsonObject{{"encode_ms", 10}, {"load_ms", 10}, {"denoise_ms", 100}, {"decode_ms", 20},
                                       {"total_ms", 140}}},
               {"spilled_mib", 0}});
    std::cout.write(bytes.constData(), std::streamsize(bytes.size()));
    std::cout << "\n" << std::flush;
    return true;
}
