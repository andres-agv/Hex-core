// ChatSession: las imágenes que crea el modelo con `create_image`. Las hace
// ImageMaker (el motor de imagen y la petición); aquí, lo que toca al turno:
// cerrar el de texto cuando no caben los dos, volver a cargarlo, enseñar la
// imagen con la respuesta y devolverle el resultado al modelo, que sigue.
#include "hexcore/chat_session.hpp"
#include "hexcore/thinking.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

#include <utility>

#include "chat_messages.hpp"

namespace hexcore {

using namespace detail;

// Lo que se escucha de ImageMaker; lo llama el constructor.
void ChatSession::connectImages() {
    connect(&m_images, &ImageMaker::activity, this, [this](const QString& text) {
        m_messages.setActivity(m_turn.answerRow, text, QStringLiteral("image"));
    });
    connect(&m_images, &ImageMaker::busyChanged, this, &ChatSession::imageWorkingChanged);
    connect(&m_images, &ImageMaker::pendingChanged, this, &ChatSession::showGenerated);
    connect(&m_images, &ImageMaker::created, this, [this](const QVariantMap& label) {
        m_turn.generated.append(label);
        showGenerated();
    });
    // Los dos modelos no caben: se cierra el de texto (al pararse, `roomMade`).
    connect(&m_images, &ImageMaker::roomNeeded, this, [this] {
        if (m_runtime.running())
            m_runtime.shutdown();
        else
            m_images.roomMade();
    });
    connect(&m_images, &ImageMaker::finished, this, &ChatSession::imageFinished);
}

// Una llamada a `create_image`: la empieza ImageMaker. Devuelve el error para
// el modelo si no se puede; vacío si ya está en marcha.
QString ChatSession::beginImage(const ToolCall& call) {
    ImageMaker::Request request;
    request.call = call;
    request.runtimePath = m_runtimePath;
    request.textModelPath = m_modelPath;
    request.vramGb = m_vramGb;
    request.textRunning = m_runtime.running();
    request.userText = m_turn.user.value(QStringLiteral("content")).toString();
    request.said = int(m_turn.said.size());
    return m_images.begin(request);
}

void ChatSession::setImageChat(bool allowed) {
    if (allowed == m_imageChat)
        return;
    m_imageChat = allowed;
    emit imageChatChanged();
}

void ChatSession::showGenerated() {
    QVariantList shown = m_turn.generated;
    const QVariantMap pending = m_images.pending();
    if (!pending.isEmpty())
        shown.append(pending);
    m_messages.setGenerated(m_turn.answerRow, shown);
}

// La imagen terminó (o no). Si se cerró el modelo de texto para hacerla, se
// vuelve a cargar y el resultado se le da cuando esté listo (`becomeReady`).
void ChatSession::imageFinished(const ToolResult& result, bool textClosed) {
    m_imageResult = result;
    if (!textClosed) {
        deliverImage();
        return;
    }
    m_restoringText = true;
    m_messages.setActivity(m_turn.answerRow, tr("Loading the chat model again…"), QStringLiteral("image"));
    launch(m_runtimePath, m_modelPath, m_arguments);
}

// El resultado de la imagen, al modelo, que sigue con su respuesta. Si la
// persona paró, lo hecho se conserva y el modelo no sigue.
void ChatSession::deliverImage() {
    const ToolResult result = std::exchange(m_imageResult, {});
    if (m_turn.stopRequested) {
        if (!result.failed) {
            m_turn.results.append(result);
            m_turn.calls = m_turn.calls.mid(0, m_turn.results.size());
            closeRound();
        }
        m_turn.calls.clear();
        m_turn.results.clear();
        m_turn.phase = TurnState::Phase::Preparing;
        if (m_turn.toolRounds.isEmpty())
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
// «Versión» y «edición» solo cuentan si en la conversación ya hay una imagen
// (`editing`): sin ella, «aquí tienes la versión de 1979» es un manual, no una imagen.
bool claimsImage(const QString& answer, const QString& request, bool editing) {
    static const QRegularExpression claim(
        QStringLiteral("aqu[ií] (la )?tienes|aqu[ií] est[aá]|he (editado|creado|hecho|generado|a[nñ]adido|"
                       "cambiado|modificado|dibujado|retocado)|nueva (versi[oó]n|edici[oó]n|imagen)|"
                       "voy a (editar|crear|hacer|generar|dibujar|retocar|modificar|cambiar)|"
                       "here (it )?is|here's|i(['’]ve| have) (edited|created|made|generated|added|changed|drawn)|"
                       "new version|i(['’]ll| will) (edit|create|make|generate|draw)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression picture(
        QStringLiteral("imagen|foto|dibujo|ilustraci[oó]n|image|picture|photo|drawing"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression change(
        QStringLiteral("versi[oó]n|edici[oó]n|version|edit"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    if (!answer.contains(claim))
        return false;
    return answer.contains(picture) || request.contains(picture) ||
           (editing && (answer.contains(change) || request.contains(change)));
}

}  // namespace

// Acabó sin llamar a create_image pero dice que la imagen ya está hecha o que la
// va a hacer («aquí tienes la nueva versión», «voy a editar la imagen»): no hay
// imagen. Se borra esa respuesta y se repite el turno una vez, recordándole que
// tiene que llamar a la herramienta. Es una heurística: pide una frase de ese
// tipo y que se hable de una imagen.
bool ChatSession::nudgeForImage(const QString& reason, const QString& visible) {
    if (!turnImages() || m_turn.imageNudged || !m_useTemplate || m_turn.stopRequested ||
        (reason != QLatin1String("eos") && reason != QLatin1String("stop")))
        return false;
    // Si en este turno ya creó una, lo que diga de ella es verdad.
    for (const QJsonValue& round : std::as_const(m_turn.toolRounds))
        for (const QJsonValue& call : round.toArray())
            if (call[QLatin1String("name")].toString() == QLatin1String("create_image"))
                return false;
    const ModelInfo& model = m_runtime.model();
    const QString answer = splitThinking(m_turn.answerPrefix + visible, model.thinkOpen, model.thinkClose,
                                         m_turn.startsOpen, true).answer;
    if (!claimsImage(answer, m_turn.user.value(QStringLiteral("content")).toString(), m_images.hasLastImage()))
        return false;
    m_turn.imageNudged = true;
    m_turn.appNote = QStringLiteral(
        "(Note from the app, not from the person: in your last reply you said the image was made or that you "
        "were making it, but you did not call create_image, so no image was created. Call create_image now, in "
        "this answer, with the whole prompt; then say in one short sentence that it is ready. Keep answering in "
        "the person's language.)");
    m_turn.answerPrefix.clear();
    m_turn.rawBlock.clear();
    m_turn.blocks = 1;
    m_messages.setText(m_turn.answerRow, m_turn.said);
    m_messages.setActivity(m_turn.answerRow, tr("Preparing the image…"), QStringLiteral("image"));
    m_engineImages = imagesIn(m_history) + imagesIn({m_turn.user});
    dispatchTurn();
    return true;
}

QVariantList ChatSession::roundImages(const QJsonArray& rounds) const {
    QVariantList labels;
    for (const QJsonValue& round : rounds)
        for (const QJsonValue& call : round.toArray()) {
            const QJsonObject image = call[QLatin1String("image")].toObject();
            if (!image.isEmpty())
                labels.append(m_images.label(image));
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
