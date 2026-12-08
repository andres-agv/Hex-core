// ChatSession: las imágenes que crea el modelo con `create_image`. Lanzar el
// motor con el modelo de imagen, hacerle sitio cerrando el de texto si no caben
// los dos (ImagePhase), pedir la imagen, guardarla y devolverle el resultado al
// modelo, que sigue su respuesta.
#include "hexcore/chat_session.hpp"
#include "hexcore/thinking.hpp"

#include <cmath>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

#include <utility>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "hexcore/image.hpp"

namespace hexcore {

using namespace detail;

// Lo que se escucha del motor del modelo de imagen; lo llama el constructor.
void ChatSession::connectImageRuntime() {
    connect(&m_imageRuntime, &RuntimeClient::ready, this, [this] {
        if (m_imagePhase != ImagePhase::Loading)
            return;
        if (m_imageRuntime.model().kind != QLatin1String("image")) {
            imageFailed(tr("the model chosen for images is not an image model"));
            if (m_imagePhase == ImagePhase::None)
                stopImageRuntime();
            return;
        }
        sendImageRequest();
    });
    const auto imageEngineLost = [this](const QString& why) {
        if (m_imagePhase == ImagePhase::Loading || m_imagePhase == ImagePhase::Generating) {
            m_imageRequestId.clear();
            imageFailed(why);
        } else if (m_imagePhase == ImagePhase::Closing) {
            restoreText();
        }
    };
    connect(&m_imageRuntime, &RuntimeClient::failed, this, imageEngineLost);
    connect(&m_imageRuntime, &RuntimeClient::stopped, this,
            [imageEngineLost] { imageEngineLost(tr("the image engine stopped")); });
    connect(&m_imageRuntime, &RuntimeClient::imageProgress, this,
            [this](const QString& id, const QString& phase, int step, int steps) {
        if (id != m_imageRequestId)
            return;
        if (!m_pendingImage.isEmpty() && steps > 0) {
            m_pendingImage.insert(QStringLiteral("step"), phase == QLatin1String("encode") ? 0 : step);
            m_pendingImage.insert(QStringLiteral("steps"), steps);
            showGenerated();
        }
        if (phase == QLatin1String("denoise") && steps > 0)
            m_messages.setActivity(m_answerRow, tr("Creating the image… %1 of %2").arg(step).arg(steps),
                                   QStringLiteral("image"));
        else if (phase == QLatin1String("decode"))
            m_messages.setActivity(m_answerRow, tr("Finishing the image…"), QStringLiteral("image"));
    });
    connect(&m_imageRuntime, &RuntimeClient::imageReceived, this, &ChatSession::imageDone);
    connect(&m_imageRuntime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject&) {
        if (id != m_imageRequestId)
            return;
        m_imageRequestId.clear();
        if (code == QLatin1String("cancelled")) {
            imageFailed({}, true);
            return;
        }
        // Con el de texto cargado no cabía: se cierra ese y se prueba otra vez.
        if (code == QLatin1String("insufficient_vram") && !m_imageSwap && !m_imageRetried &&
            !m_stopRequested && m_runtime.running()) {
            m_imageRetried = true;
            m_imageSwap = true;
            m_imagePhase = ImagePhase::Parking;
            m_messages.setActivity(m_answerRow, tr("Making room for the image model…"), QStringLiteral("image"));
            m_runtime.shutdown();
            return;
        }
        // Más grande de lo normal y no cabe en la tarjeta: más pequeña, hasta que
        // quepa o se llegue a la normal. Lo que cabe depende del modelo y de la
        // tarjeta; el motor lo dice al momento, sin empezar a pintar.
        if (code == QLatin1String("insufficient_vram") && !m_stopRequested &&
            qint64(m_imageSentSize.width()) * m_imageSentSize.height() > 1100000) {
            m_imageShrink *= 0.8;
            sendImageRequest();
            return;
        }
        if (code == QLatin1String("insufficient_vram")) {
            imageFailed(message.isEmpty() ? code : message, false, true);
            return;
        }
        imageFailed(message.isEmpty() ? code : message);
    });
}

// Una llamada a `create_image`: se comprueba y se empieza la imagen. Devuelve
// el error para el modelo si no se puede; vacío si ya está en marcha.
QString ChatSession::beginImage(const ToolCall& call) {
    if (!m_turnImages)
        return QStringLiteral("Error: no image model is set up. Tell the person they can choose one in "
                              "Settings.");
    const QString prompt = call.arguments.value(QLatin1String("prompt")).toString().trimmed();
    if (prompt.isEmpty())
        return QStringLiteral("Error: create_image needs the prompt: a detailed description of the image, "
                              "in English.");
    m_imageCall = call;
    m_imageParams = {{QStringLiteral("prompt"), prompt}};
    const QJsonValue seed = call.arguments.value(QLatin1String("seed"));
    bool numeric = seed.isDouble();
    const qint64 value = numeric ? qint64(seed.toDouble()) : seed.toString().toLongLong(&numeric);
    if (numeric && value >= 0)
        m_imageParams.insert(QStringLiteral("seed"), value);
    const QJsonValue edit = call.arguments.value(QLatin1String("edit"));
    m_imageEdit = (edit.toBool() || edit.toString() == QLatin1String("true")) &&
                  QFileInfo::exists(m_lastImagePath);
    m_imageAspect = call.arguments.value(QLatin1String("aspect")).toString();
    m_imageResolution = call.arguments.value(QLatin1String("resolution")).toString();
    const QJsonValue transparent = call.arguments.value(QLatin1String("transparent"));
    m_imageTransparent = transparent.toBool() || transparent.toString() == QLatin1String("true");
    if (m_imageResolution == QLatin1String("standard"))
        m_imageResolution.clear();
    m_imageRetried = false;
    m_imageShrink = 1.0;
    m_messages.setActivity(m_answerRow, tr("Preparing the image…"), QStringLiteral("image"));
    // El hueco de la imagen, ya con su forma: el tamaño exacto llega con el motor.
    const QSize size = imageSize(m_imageAspect, m_imageResolution, lastImageSize(), ImageInfo{});
    m_pendingImage = {{QStringLiteral("pending"), true},
                      {QStringLiteral("said"), int(m_turnSaid.size())},
                      {QStringLiteral("width"), size.width()},
                      {QStringLiteral("height"), size.height()},
                      {QStringLiteral("step"), 0},
                      {QStringLiteral("steps"), 0}};
    showGenerated();
    startImage();
    return {};
}

void ChatSession::setImageModel(const QString& path) {
    if (path == m_imageModelPath)
        return;
    m_imageModelPath = path;
    if (m_imagePhase == ImagePhase::None)
        stopImageRuntime();
}

void ChatSession::setImageChat(bool allowed) {
    if (allowed == m_imageChat)
        return;
    m_imageChat = allowed;
    emit imageChatChanged();
}

bool ChatSession::imageNeedsSwap() const {
    if (m_vramGb <= 0)
        return true;
    // Los pesos de los dos y un margen para el KV, las activaciones y lo demás.
    const double gb = 1024.0 * 1024 * 1024;
    const double needed = double(QFileInfo(m_modelPath).size()) / gb +
                          double(QFileInfo(m_imageModelPath).size()) / gb + 2.5;
    return needed > m_vramGb;
}

void ChatSession::stopImageRuntime() {
    if (m_imageRuntime.running())
        m_imageRuntime.shutdown();
}

// Empieza la imagen pedida: con el motor de imagen ya cargado, sale ahora; si
// no caben los dos modelos, antes se cierra el de texto.
void ChatSession::startImage() {
    if (m_imageRuntime.state() == RuntimeClient::State::Ready && m_imageRuntime.running()) {
        sendImageRequest();
        return;
    }
    if (imageNeedsSwap() && m_runtime.running()) {
        m_imageSwap = true;
        m_imagePhase = ImagePhase::Parking;
        m_messages.setActivity(m_answerRow, tr("Making room for the image model…"), QStringLiteral("image"));
        m_runtime.shutdown();
        return;
    }
    launchImage();
}

void ChatSession::launchImage() {
    m_imagePhase = ImagePhase::Loading;
    m_messages.setActivity(m_answerRow, tr("Loading the image model…"), QStringLiteral("image"));
    m_imageRuntime.start(m_runtimePath, {QStringLiteral("--model"), m_imageModelPath});
}

// El tamaño de la última imagen, si se está cambiando; si no, ninguno.
QSize ChatSession::lastImageSize() const {
    if (!m_imageEdit)
        return {};
    return QSize(m_lastImage.value(QLatin1String("width")).toInt(1024),
                 m_lastImage.value(QLatin1String("height")).toInt(1024));
}

void ChatSession::sendImageRequest() {
    if (m_stopRequested) {
        imageFailed({}, true);
        return;
    }
    const ImageInfo& caps = m_imageRuntime.model().image;
    // Al cambiar la última imagen, su mismo tamaño salvo que se pida otro.
    QSize size = imageSize(m_imageAspect, m_imageResolution, lastImageSize(), caps);
    if (m_imageShrink < 1.0) {
        const double k = std::sqrt(m_imageShrink);
        size = fitImageSize(QSize(int(size.width() * k), int(size.height() * k)), caps);
        if (qint64(size.width()) * size.height() < 1100000)
            size = imageSize(m_imageAspect, QString(), lastImageSize(), caps);
    }
    m_imageSentSize = size;
    QJsonObject params = m_imageParams;
    params.insert(QStringLiteral("width"), size.width());
    params.insert(QStringLiteral("height"), size.height());
    if (!m_pendingImage.isEmpty()) {
        m_pendingImage.insert(QStringLiteral("width"), size.width());
        m_pendingImage.insert(QStringLiteral("height"), size.height());
        showGenerated();
    }
    // Con fondo transparente, o al cambiar una imagen que lo tenía, la imagen
    // vuelve con su alfa (si el modelo sabe hacerlo) y la referencia va con él.
    const bool alpha = caps.alpha && (m_imageTransparent ||
                                      (m_imageEdit && m_lastImage.value(QLatin1String("transparent")).toBool()));
    if (alpha)
        params.insert(QStringLiteral("alpha"), true);
    if (m_imageEdit && caps.references) {
        RgbImage image;
        QString why;
        if (!loadRgbImage(m_lastImagePath, &image, &why, caps.alpha)) {
            imageFailed(why);
            return;
        }
        params.insert(QStringLiteral("attachment_ids"),
                      QJsonArray{m_imageRuntime.sendImage(image.pixels, image.width, image.height, image.stride,
                                                          image.alpha)});
    }
    m_imagePhase = ImagePhase::Generating;
    m_messages.setActivity(m_answerRow, tr("Creating the image…"), QStringLiteral("image"));
    m_imageRequestId = m_imageRuntime.requestImage(params);
}

void ChatSession::imageDone(const QString& id, const QJsonObject& event, const QByteArray& rgb) {
    if (id != m_imageRequestId)
        return;
    m_imageRequestId.clear();
    const int width = event.value(QStringLiteral("width")).toInt();
    const int height = event.value(QStringLiteral("height")).toInt();
    // rgb8, o rgba8 si se pidió alfa; con fondo transparente se guarda con él.
    const int channels = event.value(QStringLiteral("kind")).toString() == QLatin1String("rgba8") ? 4 : 3;
    const bool transparent = channels == 4 && event.value(QStringLiteral("transparent")).toBool();
    const qint64 stride = event.value(QStringLiteral("stride")).toInteger(qint64(width) * channels);
    if (width <= 0 || height <= 0 || stride < qint64(width) * channels || rgb.size() < stride * height) {
        imageFailed(tr("the image engine sent an incomplete image"));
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
        imageFailed(tr("the image could not be saved"));
        return;
    }
    // Con almacén, la imagen se guarda con la conversación.
    QString file = path;
    bool stored = false;
    if (persistent()) {
        const QString name = m_store->importImage(path);
        if (!name.isEmpty()) {
            file = name;
            stored = true;
            path = m_store->imagePath(name);
        }
    }
    const qint64 seed = event.value(QStringLiteral("seed")).toInteger();
    const QString prompt = m_imageParams.value(QStringLiteral("prompt")).toString();
    const QJsonObject image{
        {QStringLiteral("file"), file},
        {QStringLiteral("stored"), stored},
        {QStringLiteral("prompt"), prompt},
        {QStringLiteral("seed"), seed},
        {QStringLiteral("width"), width},
        {QStringLiteral("height"), height},
        {QStringLiteral("steps"), event.value(QStringLiteral("steps")).toInt()},
        {QStringLiteral("model"), QFileInfo(m_imageModelPath).completeBaseName()},
        {QStringLiteral("ms"),
         event.value(QStringLiteral("timings")).toObject().value(QStringLiteral("total_ms")).toDouble()},
        {QStringLiteral("edited"), event.value(QStringLiteral("references")).toInt() > 0},
        {QStringLiteral("request"), m_pendingUser.value(QStringLiteral("content")).toString()},
        // Cuánto texto había dicho antes de pedirla: el chat lo pone encima.
        {QStringLiteral("said"), int(m_turnSaid.size())}};
    QJsonObject kept = image;
    if (transparent)
        kept.insert(QStringLiteral("transparent"), true);
    m_lastImage = kept;
    m_lastImagePath = path;
    m_pendingImage.clear();
    m_turnGenerated.append(generatedLabel(kept));
    showGenerated();
    ToolResult result;
    result.callId = m_imageCall.id;
    result.name = m_imageCall.name;
    result.image = kept;
    result.text = QStringLiteral("The image was created and is shown to the person under your answer (%1x%2, seed "
                                 "%3). Prompt used: \"%4\". If they ask to retouch it, call create_image again with "
                                 "edit set to true, the whole prompt rewritten with the change and seed %3; for "
                                 "another viewpoint, angle or framing, a new image without edit or seed; for more "
                                 "resolution, the same with resolution high or max (max is about 4 megapixels, the "
                                 "most possible). Now tell "
                                 "them in one short sentence that it is ready; do not repeat the prompt, and do not repeat what you "
                                 "said before calling: they have already read it.")
                      .arg(width).arg(height).arg(seed).arg(prompt);
    if (transparent)
        result.text += QStringLiteral(" It has a transparent background.");
    else if (m_imageTransparent)
        result.text += m_imageRuntime.model().image.alpha
            ? QStringLiteral(" The background did not come out transparent: if the person needs it, offer to try "
                             "again with \"isolated on a transparent background\" in the prompt.")
            : QStringLiteral(" This image model cannot make transparent backgrounds, so it has a normal background: "
                             "tell the person, and that the hex-image model can do it.");
    if (m_imageShrink < 1.0)
        result.text += QStringLiteral(" The graphics card did not have memory for the size you asked for, so it was "
                                      "made at %1x%2, the largest that fits: mention it briefly.")
                           .arg(width).arg(height);
    if (event.value(QStringLiteral("spilled_mib")).toDouble() > 0)
        result.text += QStringLiteral(" It took longer than usual because another program is using the graphics "
                                      "card memory: mention it briefly.");
    finishImage(result);
}

void ChatSession::showGenerated() {
    QVariantList shown = m_turnGenerated;
    if (!m_pendingImage.isEmpty())
        shown.append(m_pendingImage);
    m_messages.setGenerated(m_answerRow, shown);
}

void ChatSession::imageFailed(const QString& why, bool cancelled, bool memory) {
    if (!m_pendingImage.isEmpty()) {
        m_pendingImage.clear();
        showGenerated();
    }
    ToolResult result;
    result.callId = m_imageCall.id;
    result.name = m_imageCall.name;
    result.failed = true;
    result.text = cancelled ? QStringLiteral("Error: the person cancelled the image.")
                            : QStringLiteral("Error: the image could not be created: %1. Tell the person in one "
                                             "sentence, with that reason.").arg(why);
    // Sin memoria en la tarjeta: el modelo lo sabe y puede probar más pequeña.
    if (memory) {
        const QSize tried = m_imageSentSize;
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
    finishImage(result);
}

// La imagen terminó (o no): si se cerró el modelo de texto, se cierra el de
// imagen y se vuelve a cargar el de texto antes de darle el resultado.
void ChatSession::finishImage(const ToolResult& result) {
    m_imageResult = result;
    m_imageRequestId.clear();
    if (m_imageSwap) {
        if (m_imageRuntime.running()) {
            m_imagePhase = ImagePhase::Closing;
            m_messages.setActivity(m_answerRow, tr("Loading the chat model again…"), QStringLiteral("image"));
            m_imageRuntime.shutdown();
        } else {
            restoreText();
        }
        return;
    }
    m_imagePhase = ImagePhase::None;
    deliverImage();
}

void ChatSession::restoreText() {
    m_imagePhase = ImagePhase::Restoring;
    m_imageSwap = false;
    m_messages.setActivity(m_answerRow, tr("Loading the chat model again…"), QStringLiteral("image"));
    launch(m_runtimePath, m_modelPath, m_arguments);
}

// El resultado de la imagen, al modelo, que sigue con su respuesta. Si la
// persona paró, lo hecho se conserva y el modelo no sigue.
void ChatSession::deliverImage() {
    const ToolResult result = std::exchange(m_imageResult, {});
    if (m_stopRequested) {
        if (!result.failed) {
            m_results.append(result);
            m_calls = m_calls.mid(0, m_results.size());
            closeRound();
        }
        m_calls.clear();
        m_results.clear();
        m_runningTools = false;
        if (m_toolRounds.isEmpty())
            abandonTurn(QStringLiteral("cancelled"));
        else
            finishTurn(QStringLiteral("cancelled"), {}, false);
        return;
    }
    toolFinished(result);
}

namespace {

// La respuesta dice que hay (o habrá ya) una imagen: una frase de entregar o de
// ponerse a ello, y que se hable de una imagen, aquí o en lo que pidió la persona.
bool claimsImage(const QString& answer, const QString& request) {
    static const QRegularExpression claim(
        QStringLiteral("aqu[ií] (la )?tienes|aqu[ií] est[aá]|he (editado|creado|hecho|generado|a[nñ]adido|"
                       "cambiado|modificado|dibujado|retocado)|nueva (versi[oó]n|edici[oó]n|imagen)|"
                       "voy a (editar|crear|hacer|generar|dibujar|retocar|modificar|cambiar)|"
                       "here (it )?is|here's|i(['’]ve| have) (edited|created|made|generated|added|changed|drawn)|"
                       "new version|i(['’]ll| will) (edit|create|make|generate|draw)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression picture(
        QStringLiteral("imagen|foto|dibujo|ilustraci[oó]n|versi[oó]n|edici[oó]n|image|picture|photo|drawing|"
                       "version|edit"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return answer.contains(claim) && (answer.contains(picture) || request.contains(picture));
}

}  // namespace

// Acabó sin llamar a create_image pero dice que la imagen ya está hecha o que la
// va a hacer («aquí tienes la nueva versión», «voy a editar la imagen»): no hay
// imagen. Se borra esa respuesta y se repite el turno una vez, recordándole que
// tiene que llamar a la herramienta. Es una heurística: pide una frase de ese
// tipo y que se hable de una imagen.
bool ChatSession::nudgeForImage(const QString& reason, const QString& visible) {
    if (!m_turnImages || m_imageNudged || !m_useTemplate || m_stopRequested ||
        (reason != QLatin1String("eos") && reason != QLatin1String("stop")))
        return false;
    // Si en este turno ya creó una, lo que diga de ella es verdad.
    for (const QJsonValue& round : std::as_const(m_toolRounds))
        for (const QJsonValue& call : round.toArray())
            if (call[QLatin1String("name")].toString() == QLatin1String("create_image"))
                return false;
    const ModelInfo& model = m_runtime.model();
    const QString answer = splitThinking(m_answerPrefix + visible, model.thinkOpen, model.thinkClose,
                                         m_startsOpen, true).answer;
    if (!claimsImage(answer, m_pendingUser.value(QStringLiteral("content")).toString()))
        return false;
    m_imageNudged = true;
    m_appNote = QStringLiteral(
        "(Note from the app, not from the person: in your last reply you said the image was made or that you "
        "were making it, but you did not call create_image, so no image was created. Call create_image now, in "
        "this answer, with the whole prompt; then say in one short sentence that it is ready.)");
    m_answerPrefix.clear();
    m_rawBlock.clear();
    m_blocks = 1;
    m_messages.setText(m_answerRow, m_turnSaid);
    m_messages.setActivity(m_answerRow, tr("Preparing the image…"), QStringLiteral("image"));
    m_engineImages = imagesIn(m_history) + imagesIn({m_pendingUser});
    dispatchTurn();
    return true;
}

QVariantMap ChatSession::generatedLabel(const QJsonObject& image) const {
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

QVariantList ChatSession::roundImages(const QJsonArray& rounds) const {
    QVariantList labels;
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            const QJsonObject image = call[QLatin1String("image")].toObject();
            if (!image.isEmpty())
                labels.append(generatedLabel(image));
        }
    return labels;
}

void ChatSession::saveImage(const QString& url, const QUrl& target) {
    if (!target.isLocalFile()) {
        emit sourceSaved(url, {}, tr("that is not a folder on this computer"));
        return;
    }
    const QString source = QUrl(url).toLocalFile();
    const QString path = target.toLocalFile();
    const bool same = QFileInfo(source).canonicalFilePath() == QFileInfo(path).canonicalFilePath();
    if (!same)
        QFile::remove(path);
    const bool ok = same || QFile::copy(source, path);
    emit sourceSaved(url, ok ? QDir::toNativeSeparators(path) : QString(),
                     ok ? QString() : tr("the image could not be copied"));
}

}
