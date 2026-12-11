// ImageMaker: el motor con el modelo de imagen, la petición y su resultado.
#include "hexcore/image_maker.hpp"

#include <cmath>
#include <utility>

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QStandardPaths>
#include <QUrl>

#include "chat_tools.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/image.hpp"

namespace hexcore {

using namespace detail;

namespace {

// Lo que se pide por encima de esto es «más grande de lo normal».
constexpr qint64 kNormalPixels = 1100000;

}  // namespace

ImageMaker::ImageMaker(QObject* parent) : QObject(parent) {
    connect(&m_runtime, &RuntimeClient::ready, this, [this] {
        if (m_phase != Phase::Loading)
            return;
        if (m_runtime.model().kind != QLatin1String("image")) {
            fail(tr("the model chosen for images is not an image model"));
            if (m_phase == Phase::None)
                close();
            return;
        }
        sendRequest();
    });
    connect(&m_runtime, &RuntimeClient::failed, this, &ImageMaker::engineLost);
    connect(&m_runtime, &RuntimeClient::stopped, this, [this] { engineLost(tr("the image engine stopped")); });
    connect(&m_runtime, &RuntimeClient::imageProgress, this,
            [this](const QString& id, const QString& phase, int step, int steps) {
        if (id != m_requestId)
            return;
        if (!m_pending.isEmpty() && steps > 0) {
            m_pending.insert(QStringLiteral("step"), phase == QLatin1String("encode") ? 0 : step);
            m_pending.insert(QStringLiteral("steps"), steps);
            emit pendingChanged();
        }
        if (phase == QLatin1String("denoise") && steps > 0)
            emit activity(tr("Creating the image… %1 of %2").arg(step).arg(steps));
        else if (phase == QLatin1String("decode"))
            emit activity(tr("Finishing the image…"));
    });
    connect(&m_runtime, &RuntimeClient::imageReceived, this, &ImageMaker::done);
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject&) {
        if (id != m_requestId)
            return;
        m_requestId.clear();
        if (code == QLatin1String("cancelled")) {
            fail({}, true);
            return;
        }
        // Con el de texto cargado no cabía: que se cierre ese y se prueba otra vez.
        if (code == QLatin1String("insufficient_vram") && !m_swap && !m_retried && !m_cancelled &&
            m_request.textRunning) {
            m_retried = true;
            m_swap = true;
            setPhase(Phase::Parking);
            emit activity(tr("Making room for the image model…"));
            emit roomNeeded();
            return;
        }
        // Más grande de lo normal y no cabe en la tarjeta: más pequeña, hasta que
        // quepa o se llegue a la normal. Lo que cabe depende del modelo y de la
        // tarjeta; el motor lo dice al momento, sin empezar a pintar.
        if (code == QLatin1String("insufficient_vram") && !m_cancelled &&
            qint64(m_sentSize.width()) * m_sentSize.height() > kNormalPixels) {
            m_shrink *= 0.8;
            sendRequest();
            return;
        }
        if (code == QLatin1String("insufficient_vram")) {
            fail(message.isEmpty() ? code : message, false, true);
            return;
        }
        fail(message.isEmpty() ? code : message);
    });
}

// El motor de imagen se cerró o falló: a media imagen es un fallo; cerrándolo
// tras la imagen, ya se puede entregar.
void ImageMaker::engineLost(const QString& why) {
    if (m_phase == Phase::Loading || m_phase == Phase::Generating) {
        m_requestId.clear();
        fail(why);
    } else if (m_phase == Phase::Closing) {
        setPhase(Phase::None);
        m_swap = false;
        emit finished(std::exchange(m_result, {}), true);
    }
}

// Por dónde va; al empezar y al acabar de trabajar se avisa (`busyChanged`).
void ImageMaker::setPhase(Phase phase) {
    const bool was = busy();
    m_phase = phase;
    if (busy() != was)
        emit busyChanged();
}

void ImageMaker::setModel(const QString& path) {
    if (path == m_modelPath)
        return;
    m_modelPath = path;
    if (!busy())
        close();
}

bool ImageMaker::needsSwap(const QString& textModelPath, double vramGb) const {
    if (vramGb <= 0)
        return true;
    // Los pesos de los dos y un margen para el KV, las activaciones y lo demás.
    const double gb = 1024.0 * 1024 * 1024;
    const double needed = double(QFileInfo(textModelPath).size()) / gb +
                          double(QFileInfo(m_modelPath).size()) / gb + 2.5;
    return needed > vramGb;
}

void ImageMaker::close() {
    if (m_runtime.running())
        m_runtime.shutdown();
}

QString ImageMaker::begin(const Request& request) {
    const ToolCall& call = request.call;
    const QString prompt = call.arguments.value(QLatin1String("prompt")).toString().trimmed();
    if (prompt.isEmpty())
        return QStringLiteral("Error: create_image needs the prompt: a detailed description of the image, "
                              "in English.");
    m_request = request;
    m_params = {{QStringLiteral("prompt"), prompt}};
    const QJsonValue seed = call.arguments.value(QLatin1String("seed"));
    bool numeric = seed.isDouble();
    const qint64 value = numeric ? qint64(seed.toDouble()) : seed.toString().toLongLong(&numeric);
    if (numeric && value >= 0)
        m_params.insert(QStringLiteral("seed"), value);
    const QJsonValue edit = call.arguments.value(QLatin1String("edit"));
    m_edit = (edit.toBool() || edit.toString() == QLatin1String("true")) && QFileInfo::exists(m_lastPath);
    m_aspect = call.arguments.value(QLatin1String("aspect")).toString();
    m_resolution = call.arguments.value(QLatin1String("resolution")).toString();
    const QJsonValue transparent = call.arguments.value(QLatin1String("transparent"));
    m_transparent = transparent.toBool() || transparent.toString() == QLatin1String("true");
    if (m_resolution == QLatin1String("standard"))
        m_resolution.clear();
    m_cancelled = false;
    m_swap = false;
    m_retried = false;
    m_shrink = 1.0;
    emit activity(tr("Preparing the image…"));
    // El hueco de la imagen, ya con su forma: el tamaño exacto llega con el motor.
    const QSize size = imageSize(m_aspect, m_resolution, lastSize(), ImageInfo{}, m_edit);
    m_pending = {{QStringLiteral("pending"), true},
                 {QStringLiteral("said"), request.said},
                 {QStringLiteral("width"), size.width()},
                 {QStringLiteral("height"), size.height()},
                 {QStringLiteral("step"), 0},
                 {QStringLiteral("steps"), 0}};
    emit pendingChanged();
    start();
    return {};
}

// Con el motor de imagen ya cargado, sale ahora; si no caben los dos modelos,
// antes se pide que se cierre el de texto.
void ImageMaker::start() {
    if (m_runtime.state() == RuntimeClient::State::Ready && m_runtime.running()) {
        sendRequest();
        return;
    }
    if (m_request.textRunning && needsSwap(m_request.textModelPath, m_request.vramGb)) {
        m_swap = true;
        setPhase(Phase::Parking);
        emit activity(tr("Making room for the image model…"));
        emit roomNeeded();
        return;
    }
    launch();
}

void ImageMaker::roomMade() {
    if (m_phase != Phase::Parking)
        return;
    if (m_cancelled)
        fail({}, true);
    else if (m_runtime.state() == RuntimeClient::State::Ready)
        sendRequest();
    else
        launch();
}

void ImageMaker::cancel() {
    m_cancelled = true;
    if (m_phase == Phase::Generating && !m_requestId.isEmpty())
        m_runtime.cancel(m_requestId);
}

void ImageMaker::launch() {
    setPhase(Phase::Loading);
    emit activity(tr("Loading the image model…"));
    m_runtime.start(m_request.runtimePath, {QStringLiteral("--model"), m_modelPath});
}

// El tamaño de la última imagen, si se está cambiando; si no, ninguno.
QSize ImageMaker::lastSize() const {
    if (!m_edit)
        return {};
    return QSize(m_last.value(QLatin1String("width")).toInt(1024), m_last.value(QLatin1String("height")).toInt(1024));
}

void ImageMaker::sendRequest() {
    if (m_cancelled) {
        fail({}, true);
        return;
    }
    const ImageInfo& caps = m_runtime.model().image;
    // Al cambiar la última imagen, su mismo tamaño salvo que se pida otro. Sin
    // ella de referencia, no más de lo que el modelo pinta de una vez.
    const bool fromReference = m_edit && caps.references;
    QSize size = imageSize(m_aspect, m_resolution, lastSize(), caps, fromReference);
    const QSize wanted = imageSize(m_aspect, m_resolution, lastSize(), caps, true);
    m_capped = qint64(wanted.width()) * wanted.height() > qint64(size.width()) * size.height();
    if (m_shrink < 1.0) {
        const double k = std::sqrt(m_shrink);
        size = fitImageSize(QSize(int(size.width() * k), int(size.height() * k)), caps);
        if (qint64(size.width()) * size.height() < kNormalPixels)
            size = imageSize(m_aspect, QString(), lastSize(), caps, fromReference);
    }
    m_sentSize = size;
    QJsonObject params = m_params;
    params.insert(QStringLiteral("width"), size.width());
    params.insert(QStringLiteral("height"), size.height());
    if (!m_pending.isEmpty()) {
        m_pending.insert(QStringLiteral("width"), size.width());
        m_pending.insert(QStringLiteral("height"), size.height());
        emit pendingChanged();
    }
    // Con fondo transparente, o al cambiar una imagen que lo tenía, la imagen
    // vuelve con su alfa (si el modelo sabe hacerlo) y la referencia va con él.
    const bool alpha = caps.alpha && (m_transparent || (m_edit && m_last.value(QLatin1String("transparent")).toBool()));
    if (alpha)
        params.insert(QStringLiteral("alpha"), true);
    if (m_edit && caps.references) {
        RgbImage image;
        QString why;
        if (!loadRgbImage(m_lastPath, &image, &why, caps.alpha)) {
            fail(why);
            return;
        }
        params.insert(QStringLiteral("attachment_ids"),
                      QJsonArray{m_runtime.sendImage(image.pixels, image.width, image.height, image.stride,
                                                     image.alpha)});
    }
    setPhase(Phase::Generating);
    emit activity(tr("Creating the image…"));
    m_requestId = m_runtime.requestImage(params);
}

void ImageMaker::done(const QString& id, const QJsonObject& event, const QByteArray& rgb) {
    if (id != m_requestId)
        return;
    m_requestId.clear();
    const int width = event.value(QStringLiteral("width")).toInt();
    const int height = event.value(QStringLiteral("height")).toInt();
    // rgb8, o rgba8 si se pidió alfa; con fondo transparente se guarda con él.
    const int channels = event.value(QStringLiteral("kind")).toString() == QLatin1String("rgba8") ? 4 : 3;
    const bool transparent = channels == 4 && event.value(QStringLiteral("transparent")).toBool();
    const qint64 stride = event.value(QStringLiteral("stride")).toInteger(qint64(width) * channels);
    if (width <= 0 || height <= 0 || stride < qint64(width) * channels || rgb.size() < stride * height) {
        fail(tr("the image engine sent an incomplete image"));
        return;
    }
    QImage picture(reinterpret_cast<const uchar*>(rgb.constData()), width, height, int(stride),
                   channels == 4 ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    if (channels == 4 && !transparent)
        picture = picture.convertToFormat(QImage::Format_RGB888);
    QDir temp(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    const QString key = QString::fromLatin1(QCryptographicHash::hash(rgb, QCryptographicHash::Sha1).toHex().left(16));
    QString path = temp.filePath(QStringLiteral("Hex-core/images/%1.png").arg(key));
    if (!temp.mkpath(QStringLiteral("Hex-core/images")) || !picture.save(path, "PNG")) {
        fail(tr("the image could not be saved"));
        return;
    }
    // Con almacén, la imagen se guarda con la conversación.
    QString file = path;
    bool stored = false;
    if (m_store && m_store->isOpen()) {
        const QString name = m_store->importImage(path);
        if (!name.isEmpty()) {
            file = name;
            stored = true;
            path = m_store->imagePath(name);
        }
    }
    const qint64 seed = event.value(QStringLiteral("seed")).toInteger();
    const QString prompt = m_params.value(QStringLiteral("prompt")).toString();
    QJsonObject image{
        {QStringLiteral("file"), file},
        {QStringLiteral("stored"), stored},
        {QStringLiteral("prompt"), prompt},
        {QStringLiteral("seed"), seed},
        {QStringLiteral("width"), width},
        {QStringLiteral("height"), height},
        {QStringLiteral("steps"), event.value(QStringLiteral("steps")).toInt()},
        {QStringLiteral("model"), QFileInfo(m_modelPath).completeBaseName()},
        {QStringLiteral("ms"), event.value(QStringLiteral("timings")).toObject().value(QStringLiteral("total_ms")).toDouble()},
        {QStringLiteral("edited"), event.value(QStringLiteral("references")).toInt() > 0},
        {QStringLiteral("request"), m_request.userText},
        // Cuánto texto había dicho antes de pedirla: el chat lo pone encima.
        {QStringLiteral("said"), m_request.said}};
    if (transparent)
        image.insert(QStringLiteral("transparent"), true);
    m_last = image;
    m_lastPath = path;
    m_pending.clear();
    emit created(label(image));
    ToolResult result;
    result.callId = m_request.call.id;
    result.name = m_request.call.name;
    result.image = image;
    result.text = QStringLiteral("The image was created and is shown to the person under your answer (%1x%2, seed "
                                 "%3). Prompt used: \"%4\". If they ask to retouch it, call create_image again with "
                                 "edit set to true, the whole prompt rewritten with the change and seed %3; for "
                                 "another viewpoint, angle or framing, a new image without edit or seed. Now tell "
                                 "them in one short sentence that it is ready; do not repeat the prompt, and do not repeat what you "
                                 "said before calling: they have already read it.")
                      .arg(width).arg(height).arg(seed).arg(prompt);
    if (transparent)
        result.text += QStringLiteral(" It has a transparent background.");
    else if (m_transparent)
        result.text += m_runtime.model().image.alpha
            ? QStringLiteral(" The background did not come out transparent: if the person needs it, offer to try "
                             "again with \"isolated on a transparent background\" in the prompt.")
            : QStringLiteral(" This image model cannot make transparent backgrounds, so it has a normal background: "
                             "tell the person, and that the hex-image model can do it.");
    const bool enlarges = m_runtime.model().image.references;
    if (m_capped && enlarges)
        result.text += QStringLiteral(" It was made at %1x%2 and not larger: in one go the image model repeats the "
                                      "subject. If the person wants it bigger, call create_image with edit set to "
                                      "true, the same prompt and seed %3, and resolution max.")
                           .arg(width).arg(height).arg(seed);
    else if (m_capped)
        result.text += QStringLiteral(" It was made at %1x%2, the most this image model paints well: larger, it "
                                      "repeats the subject, and it cannot enlarge an image. Tell the person briefly.")
                           .arg(width).arg(height);
    else if (enlarges)
        result.text += QStringLiteral(" For more resolution, call create_image with edit set to true, the same prompt "
                                      "and seed %1, and resolution max (about 4 megapixels, the most possible).")
                           .arg(seed);
    if (m_shrink < 1.0)
        result.text += QStringLiteral(" The graphics card did not have memory for the size you asked for, so it was "
                                      "made at %1x%2, the largest that fits: mention it briefly.")
                           .arg(width).arg(height);
    if (event.value(QStringLiteral("spilled_mib")).toDouble() > 0)
        result.text += QStringLiteral(" It took longer than usual because another program is using the graphics "
                                      "card memory: mention it briefly.");
    finish(result);
}

void ImageMaker::fail(const QString& why, bool cancelled, bool memory) {
    if (!m_pending.isEmpty()) {
        m_pending.clear();
        emit pendingChanged();
    }
    ToolResult result;
    result.callId = m_request.call.id;
    result.name = m_request.call.name;
    result.failed = true;
    result.text = cancelled ? QStringLiteral("Error: the person cancelled the image.")
                            : QStringLiteral("Error: the image could not be created: %1. Tell the person in one "
                                             "sentence, with that reason.").arg(why);
    // Sin memoria en la tarjeta: el modelo lo sabe y puede probar más pequeña.
    if (memory) {
        const QSize tried = m_sentSize;
        const bool small = qint64(tried.width()) * tried.height() <= 600000;
        result.text = small
            ? QStringLiteral("Error: the graphics card does not have enough free memory for the image model, not even "
                             "at %1x%2, the smallest size (%3). Do not try again: tell the person in one sentence and "
                             "suggest closing programs that use the graphics card.")
                  .arg(tried.width()).arg(tried.height()).arg(why)
            : QStringLiteral("Error: the graphics card does not have enough free memory to create the image at "
                             "%1x%2 (%3). Call create_image again right away with the same prompt and resolution "
                             "low (about 0.5 megapixels), which needs less memory, and then tell the person it was "
                             "made smaller because of the graphics card.")
                  .arg(tried.width()).arg(tried.height()).arg(why);
    }
    finish(result);
}

// La imagen terminó (o no): si se cerró el modelo de texto, antes se cierra el
// de imagen, para que el de texto tenga la tarjeta al volver.
void ImageMaker::finish(const ToolResult& result) {
    m_requestId.clear();
    if (m_swap && m_runtime.running()) {
        m_result = result;
        setPhase(Phase::Closing);
        emit activity(tr("Loading the chat model again…"));
        m_runtime.shutdown();
        return;
    }
    setPhase(Phase::None);
    emit finished(result, std::exchange(m_swap, false));
}

QVariantMap ImageMaker::label(const QJsonObject& image) const {
    const QString file = image[QLatin1String("file")].toString();
    const QString path = !image[QLatin1String("stored")].toBool() ? file
                         : m_store                                 ? m_store->imagePath(file)
                                                                   : QString();
    return QVariantMap{{QStringLiteral("url"), QUrl::fromLocalFile(path).toString()},
                       {QStringLiteral("path"), path},
                       {QStringLiteral("prompt"), image[QLatin1String("prompt")].toString()},
                       {QStringLiteral("seed"), QString::number(image[QLatin1String("seed")].toInteger())},
                       {QStringLiteral("width"), image[QLatin1String("width")].toInt()},
                       {QStringLiteral("height"), image[QLatin1String("height")].toInt()},
                       {QStringLiteral("steps"), image[QLatin1String("steps")].toInt()},
                       {QStringLiteral("model"), image[QLatin1String("model")].toString()},
                       {QStringLiteral("seconds"), image[QLatin1String("ms")].toDouble() / 1000.0},
                       {QStringLiteral("edited"), image[QLatin1String("edited")].toBool()},
                       {QStringLiteral("transparent"), image[QLatin1String("transparent")].toBool()},
                       {QStringLiteral("request"), image[QLatin1String("request")].toString()},
                       {QStringLiteral("said"), image[QLatin1String("said")].toInt()}};
}

void ImageMaker::setLastImage(const QJsonObject& image) {
    m_last = image;
    m_lastPath = label(image).value(QStringLiteral("path")).toString();
}

void ImageMaker::forgetLastImage() {
    m_last = {};
    m_lastPath.clear();
}

}
