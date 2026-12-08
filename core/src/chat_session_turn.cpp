// ChatSession: el turno de la persona. Desde que se envía el mensaje hasta que
// la respuesta queda en la conversación: el prompt, los tramos de una respuesta
// larga, el recorte cuando no cabe y el cierre.
#include "hexcore/chat_session.hpp"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>

#include <utility>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "hexcore/document.hpp"
#include "hexcore/image.hpp"
#include "hexcore/system_prompt.hpp"
#include "hexcore/thinking.hpp"

namespace hexcore {

using namespace detail;

namespace {
// Una respuesta que llega al tope de un tramo se sigue sola, hasta este número de tramos.
const int kMaxBlocks = 4;
}

void ChatSession::send(const QString& text, const QStringList& images, const QStringList& documents, bool web) {
    const QString trimmed = text.trimmed();
    if (m_state != State::Ready || (trimmed.isEmpty() && images.isEmpty() && documents.isEmpty()))
        return;
    m_background.drop(true);
    if (!images.isEmpty() && !vision())
        return;
    // Con almacén cada imagen se copia a él: el mensaje no depende de que el
    // fichero original siga en su sitio.
    QStringList pictures, stored;
    for (const QString& image : images) {
        QString picture = localPath(image);
        const QString name = persistent() ? m_store->importImage(picture) : QString();
        if (!name.isEmpty()) {
            stored.append(name);
            picture = m_store->imagePath(name);
        }
        pictures.append(picture);
    }
    // A cada documento se le saca el texto ahora: es lo que se envía y lo que se
    // guarda. Entre todos no pasan de medio contexto (a unos tres caracteres por
    // token); lo que sobre se corta, y se dice dentro del propio texto.
    QJsonArray papers;
    QList<StoredDocument> storedPapers;
    QString unreadable;
    qsizetype room = qMax(2000, contextLength() / 2 * 3);
    for (const QString& path : documents) {
        Document document;
        QString why;
        if (!loadDocument(localPath(path), &document, &why)) {
            if (unreadable.isEmpty())
                unreadable = QStringLiteral("%1: %2").arg(document.name, why);
            papers.append(documentEntry(document.name, {}, false));
            continue;
        }
        document.text = defuseMarks(document.text, modelMarks());
        const bool truncated = document.text.size() > room;
        if (truncated)
            document.text = document.text.left(room) +
                            QStringLiteral("\n[… the document continues: only the first %1 of %2 characters are included]")
                                .arg(room).arg(document.text.size());
        room = qMax(qsizetype(0), room - document.text.size());
        papers.append(documentEntry(document.name, document.text, truncated));
        storedPapers.append({document.name, document.text, truncated});
    }
    m_pendingUser = chatMessage(QStringLiteral("user"), trimmed, pictures, papers);
    const int userRow = m_messages.append(QStringLiteral("user"), trimmed, {}, pictures, documentLabels(papers));
    m_answerRow = m_messages.append(QStringLiteral("assistant"), {});
    m_stopRequested = false;
    m_imagesRetried = false;
    m_turnLevel = canThink() ? m_thinkingLevel : 0;
    m_answerPrefix.clear();
    m_blocks = 1;
    m_rebuilt = false;
    resetTools();
    m_turnTools = canUseTools();
    m_turnWeb = web && webAvailable();
    m_turnImages = m_turnTools && m_imageChat && !m_imageModelPath.isEmpty() && QFileInfo::exists(m_imageModelPath);
    if (persistent()) {
        // La conversación se crea en disco con su primer mensaje, no antes.
        if (m_conversation == 0) {
            m_conversation = m_store->createConversation(
                titleFor(!trimmed.isEmpty() ? trimmed
                         : !papers.isEmpty() ? papers.first()[QLatin1String("name")].toString()
                                             : tr("Image")),
                architecture());
            emit conversationChanged();
        }
        m_userMessage = m_store->appendMessage(m_conversation, QStringLiteral("user"), trimmed, stored,
                                               storedPapers);
        m_messages.setStoredId(userRow, m_userMessage);
        m_answerMessage = m_store->appendMessage(m_conversation, QStringLiteral("assistant"), {});
        reloadConversations();
    }
    // Un documento que no se pudo leer: el mensaje se queda en pantalla con el
    // porqué y no se le envía al modelo.
    if (!unreadable.isEmpty()) {
        m_messages.setNote(m_answerRow, unreadable);
        saveTurn({}, unreadable, false);
        m_answerRow = -1;
        m_pendingUser = {};
        return;
    }
    // Mejor recortar antes que quedarse sin sitio a media respuesta: lo que ya
    // hay más lo que traen los documentos.
    if (m_contextUsed + int(documentChars(m_pendingUser) / 3) + headroom() > contextLength())
        dropOldest();
    dispatchTurn();
}

// El turno en curso se deja sin enviar al modelo, con el porqué.
void ChatSession::abandonTurn(const QString& why) {
    dropAttachments();
    resetTools();
    m_messages.setActivity(m_answerRow, {});
    m_messages.setNote(m_answerRow, why);
    saveTurn({}, why, false);
    m_answerRow = -1;
    m_pendingUser = {};
    m_stopRequested = false;
    if (m_state == State::Generating)
        setState(State::Ready);
}

// El sitio que conviene tener libre antes de pedir un tramo de respuesta.
int ChatSession::headroom() const {
    return qMin(contextLength() / 2, m_blockTokens + 512);
}

// Una respuesta cortada se sigue sola: se reenvía el mismo prompt con lo que el
// modelo llevaba dicho detrás, sin cerrar su turno, y él continúa donde estaba.
// Si se cortó por el tope de longitud, el motor conserva todo y solo genera; si
// fue porque el contexto se llenó (o está a punto), antes se sueltan los turnos
// más antiguos y el motor reprocesa lo que queda, una sola vez por respuesta.
// Devuelve false si no hay cómo seguir: la respuesta se queda como está, con su nota.
bool ChatSession::continueAnswer(const QString& reason, const QString& visible) {
    const bool full = reason == QLatin1String("context_full");
    if (!m_useTemplate || m_stopRequested || visible.isEmpty() ||
        (!full && reason != QLatin1String("max_tokens")) || m_blocks >= kMaxBlocks)
        return false;
    const bool needsRoom = full || m_contextUsed + headroom() > contextLength();
    m_answerPrefix += visible;
    if (needsRoom && (m_rebuilt || !dropOldest())) {
        m_answerPrefix.chop(visible.size());
        return false;
    }
    if (needsRoom)
        m_rebuilt = true;
    else
        m_engineImages = imagesIn(m_history) + imagesIn({m_pendingUser});   // ya las tiene todas
    ++m_blocks;
    dispatchTurn();
    return true;
}

// Pone en pantalla lo generado hasta ahora, con el razonamiento aparte.
void ChatSession::showAnswer(const QString& raw, bool final) {
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(raw, model.thinkOpen, model.thinkClose, m_startsOpen, final);
    QString answer = parts.answer;
    QString thinking = parts.thinking;
    if (m_turnTools) {
        // Las llamadas a herramientas no se enseñan: mientras escribe una, se
        // dice qué está haciendo.
        const ToolCallScan scan = scanToolCalls(answer, model.tools, final);
        answer = final ? scan.text.trimmed() : scan.text;
        if (!m_turnThinking.isEmpty())
            thinking = m_turnThinking + (thinking.isEmpty() ? QString() : QStringLiteral("\n\n") + thinking);
        // Un documento largo tarda en escribirse: que se vea qué está haciendo.
        if (scan.open) {
            // Sin web ni imágenes solo puede ser un documento; si no, se sabe
            // cuando asoma el nombre de la herramienta.
            if (parts.answer.contains(QLatin1String("create_image")))
                m_messages.setActivity(m_answerRow, tr("Preparing the image…"), QStringLiteral("image"));
            else if ((!m_turnWeb && !m_turnImages) || parts.answer.contains(QLatin1String("create_document")))
                m_messages.setActivity(m_answerRow, tr("Writing the document…"), QStringLiteral("document"));
            else if (m_turnWeb)
                m_messages.setActivity(m_answerRow, tr("Using the web…"));
        }
        else if (!answer.trimmed().isEmpty() || !parts.thinking.isEmpty())
            m_messages.setActivity(m_answerRow, {});
    } else if (!raw.isEmpty()) {
        m_messages.setActivity(m_answerRow, {});
    }
    m_messages.setThinking(m_answerRow, thinking);
    // Detrás de lo que dijo antes de llamar a herramientas, si dijo algo.
    m_messages.setText(m_answerRow, withSaid(answer));
}

void ChatSession::dispatchTurn() {
    // El motor se soltó por falta de uso (o se está soltando): se vuelve a
    // cargar y el turno sale cuando esté listo.
    if (m_asleep || m_unloading) {
        m_wakeTurn = true;
        setState(State::Loading);
        if (m_asleep)
            launch(m_runtimePath, m_modelPath, m_arguments);
        return;
    }
    // Cuánto puede razonar: un tope de tokens según el nivel, sin comerse más de
    // un tercio del contexto. Con nivel 0 se le pide que no piense.
    static const int kBudget[] = {0, 512, 2048, 6144};
    static const char* const kEffort[] = {"", "low", "medium", "high"};
    const bool think = m_turnLevel > 0;
    m_rawBlock.clear();
    m_startsOpen = false;
    QJsonObject generation{{QStringLiteral("max_thinking_tokens"),
                            think ? qMin(kBudget[m_turnLevel], contextLength() / 3) : 0},
                           {QStringLiteral("max_visible_tokens"), m_blockTokens}};
    if (m_temperature >= 0)
        generation.insert(QStringLiteral("temperature"), m_temperature);
    const auto reject = [this](const QString& why) {
        dropAttachments();
        if (!m_answerPrefix.isEmpty()) {
            // A media respuesta: se conserva lo que ya había dicho.
            finishTurn(why, {}, true);
            return;
        }
        abandonTurn(why);
    };
    const auto upload = [this](const QString& path, QString* why) {
        RgbImage image;
        if (!loadRgbImage(path, &image, why))
            return false;
        m_attachments.append(m_runtime.sendImage(image.pixels, image.width, image.height, image.stride));
        return true;
    };
    // La memoria se pide una vez por conversación y se congela (ver MemoryHooks).
    if (!m_memoryFrozen) {
        m_memoryBlock = m_memory && m_useTemplate ? m_memory->contextFor(m_conversation, contextLength()) : QString();
        m_memoryNote = m_memory && m_useTemplate ? m_memory->closingNote() : QString();
        m_personalityBlock = m_useTemplate ? m_personality : QString();
        m_memoryFrozen = true;
    }
    // Las instrucciones de las herramientas y la memoria van al principio del
    // prompt: si cambian (se pone o se quita la web, se reabre la conversación
    // con otra memoria), el motor reprocesa todo, imágenes incluidas.
    const QString system = systemPreamble(
        m_personalityBlock, m_memoryBlock, m_turnTools ? toolInstructions(m_turnWeb, m_turnImages) : QString(),
        m_memoryNote);
    if (m_useTemplate && system != m_lastSystem) {
        m_engineImages = 0;
        m_lastSystem = system;
    }
    // Se adjuntan las imágenes que el motor no tiene: con plantilla, las de la
    // conversación que aún no se le han dado (todas, si se acaba de reabrir) y
    // las del mensaje nuevo, en el orden en que aparecen. Si formatea el motor,
    // solo las del mensaje nuevo, que es donde él sabe colocarlas.
    if (m_useTemplate) {
        int seen = 0;
        for (int i = 0; i < m_history.size(); ++i) {
            QStringList images = imagesOf(m_history.at(i));
            const qsizetype before = images.size();
            for (qsizetype k = 0; k < images.size();) {
                // Si el fichero ya no está o no se puede leer, ese mensaje se
                // queda sin esa imagen para el modelo y la conversación sigue.
                if (seen++ < m_engineImages || upload(images.at(k), nullptr))
                    ++k;
                else
                    images.removeAt(k);
            }
            if (images.size() != before) {
                const QJsonObject message = m_history.at(i).toObject();
                m_history.replace(i, chatMessage(message.value(QStringLiteral("role")).toString(),
                                                 message.value(QStringLiteral("content")).toString(), images,
                                                 message.value(QStringLiteral("documents")).toArray()));
            }
        }
    }
    int given = imagesIn(m_history);
    for (const QString& image : imagesOf(m_pendingUser)) {
        // Al seguir una respuesta cortada el motor ya tiene las del mensaje.
        if (given++ < m_engineImages)
            continue;
        QString why;
        if (!upload(image, &why)) {
            reject(why);
            return;
        }
    }
    QJsonArray payload = forEngine({m_pendingUser});
    if (m_useTemplate) {
        ChatTemplate::Inputs inputs;
        // La memoria y las instrucciones de las herramientas van delante como
        // mensaje de sistema; las herramientas se declaran con la plantilla.
        if (!system.isEmpty())
            inputs.messages.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                                               {QStringLiteral("content"), system}});
        if (m_turnTools) {
            if (m_turnWeb)
                inputs.tools = WebTools::declarations();
            inputs.tools.append(documentDeclaration());
            if (m_turnImages)
                inputs.tools.append(imageDeclaration());
        }
        for (const QJsonValue& message : forTemplate(m_history))
            inputs.messages.append(message);
        QJsonObject user = forTemplate({m_pendingUser}).first().toObject();
        // Las notas de la app (dijo que había hecho la imagen sin pedirla, o acabó
        // sin contestar) van aquí; no quedan en la conversación.
        if (!m_appNote.isEmpty())
            user.insert(QStringLiteral("content"),
                        user.value(QStringLiteral("content")).toString() + QStringLiteral("\n\n") + m_appNote);
        inputs.messages.append(user);
        // Las vueltas de herramientas de este mensaje que ya terminaron.
        for (const QJsonValue& message : forTemplate(m_toolMessages))
            inputs.messages.append(message);
        inputs.bosToken = m_runtime.model().bosToken;
        inputs.eosToken = m_runtime.model().eosToken;
        inputs.extra = {{QStringLiteral("enable_thinking"), think}};
        // Para las plantillas que gradúan el razonamiento; las demás lo ignoran.
        if (think)
            inputs.extra.insert(QStringLiteral("reasoning_effort"), QLatin1String(kEffort[m_turnLevel]));
        QString prompt, renderError;
        if (!m_template.render(inputs, &prompt, &renderError)) {
            // La plantilla rechazó esta conversación: se dice, no se envía otra cosa.
            reject(renderError);
            return;
        }
        // Si la plantilla acaba con la marca que abre el razonamiento, lo que se
        // genere empieza dentro de él; el motor tiene que saberlo para contarlo,
        // salvo que al seguir una respuesta cortada ya lo hubiera cerrado.
        // Puede acabar con la marca y una etiqueta («<|channel>thought»).
        const ModelInfo& model = m_runtime.model();
        m_startsOpen = think && promptOpensThinking(prompt, model.thinkOpen, model.thinkClose);
        if (splitThinking(m_answerPrefix, model.thinkOpen, model.thinkClose, m_startsOpen, true).open)
            generation.insert(QStringLiteral("thinking_open"), true);
        // Lo que el modelo llevaba dicho de esta respuesta, si se está siguiendo.
        payload = {chatMessage(QStringLiteral("user"), prompt + m_answerPrefix)};
        generation.insert(QStringLiteral("preformatted"), true);
        // El prompt lleva la conversación entera; el motor salta lo que ya tiene.
        generation.insert(QStringLiteral("reuse_prefix"), true);
        // El cierre del turno lo pone la plantilla en el prompt siguiente.
        generation.insert(QStringLiteral("close_turn"), false);
        // El modelo que tras una llamada abre él mismo la respuesta se corta ahí:
        // la respuesta la pone este cliente.
        if (m_turnTools && !model.tools.responseOpen.isEmpty())
            generation.insert(QStringLiteral("stop_tokens"), QJsonArray{model.tools.responseOpen});
    } else if (!m_synced) {
        // El motor no tiene esta conversación (se acaba de reabrir, se recortó o
        // un turno falló): se vacía y se le da entera, con el mensaje nuevo al final.
        // Las imágenes de los mensajes anteriores no van: el motor solo sabe
        // colocar las del mensaje nuevo.
        resetEngine();
        payload = forEngine(m_history);
        payload.append(forEngine({m_pendingUser}).first());
    }
    m_turnId = m_runtime.sendTurn(payload, generation, QStringLiteral("0"), m_attachments);
    setState(State::Generating);
}

// Los adjuntos subidos para el turno en curso que el motor no haya consumido.
void ChatSession::dropAttachments() {
    for (const QString& attachment : std::as_const(m_attachments))
        m_runtime.send({{QStringLiteral("type"), QStringLiteral("attachment_drop")},
                        {QStringLiteral("attachment_id"), attachment}});
    m_attachments.clear();
}

// Quita del principio los turnos más antiguos hasta dejar la conversación en la
// mitad del contexto, la misma regla que helios_server. Siguen en pantalla. El
// tamaño de cada turno se estima por sus caracteres, con la proporción que da
// lo que ya hay en el KV. Devuelve false si no queda nada que quitar.
bool ChatSession::dropOldest() {
    const auto chars = [](const QJsonValue& message) {
        // Una imagen ocupa unos cientos de tokens, sea cual sea su texto.
        return message.toObject().value(QStringLiteral("content")).toString().size() + 16 +
               900 * message.toObject().value(QStringLiteral("images")).toArray().size() +
               documentChars(message);
    };
    const auto role = [](const QJsonValue& message) {
        return message.toObject().value(QStringLiteral("role")).toString();
    };
    // Un mensaje de sistema al principio no se toca.
    const int sys = !m_history.isEmpty() && role(m_history.first()) == QLatin1String("system") ? 1 : 0;
    const int old = int(m_history.size()) - sys;
    if (old <= 0)
        return false;
    qsizetype held = 0;
    for (const QJsonValue& message : std::as_const(m_history))
        held += chars(message);
    const double charsPerToken = m_contextUsed > 256 ? double(held) / m_contextUsed : 3.0;
    const double budget = 0.5 * contextLength() * charsPerToken;
    double left = double(held + chars(m_pendingUser) + m_answerPrefix.size());
    int count = 0;
    while (count < old && (count == 0 || left > budget))
        left -= chars(m_history.at(sys + count++));
    // Lo que queda empieza por un mensaje de la persona.
    while (count < old && role(m_history.at(sys + count)) != QLatin1String("user"))
        ++count;
    for (int i = 0; i < count; ++i)
        m_history.removeAt(sys);
    m_trimmed += count;
    ++m_compactions;
    m_synced = false;
    // El principio del prompt cambia: el motor reprocesa todo, imágenes incluidas.
    m_engineImages = 0;
    // Ya no se sabe cuánto ocupa lo que queda hasta que el motor lo procese.
    m_contextUsed = 0;
    emit statsChanged();
    return true;
}

void ChatSession::stop() {
    if (m_state != State::Generating || m_stopRequested)
        return;
    // Creando una imagen: se cancela si ya está en el motor; si no, se deja de
    // hacer en cuanto se pueda. El modelo de texto vuelve igualmente.
    if (m_imagePhase != ImagePhase::None) {
        m_stopRequested = true;
        if (m_imagePhase == ImagePhase::Generating && !m_imageRequestId.isEmpty())
            m_imageRuntime.cancel(m_imageRequestId);
        return;
    }
    // Ejecutando herramientas: no hay nada en el motor que cortar. La vuelta a
    // medias se pierde; lo de las anteriores, si las hubo, se conserva.
    if (m_runningTools) {
        m_tools.cancel();
        m_runningTools = false;
        m_calls.clear();
        m_results.clear();
        if (m_toolRounds.isEmpty())
            abandonTurn(QStringLiteral("cancelled"));
        else
            finishTurn(QStringLiteral("cancelled"), {}, false);
        return;
    }
    m_stopRequested = true;
    // Si el turno aún no está activo el motor lo rechaza; se repite en `turnStarted`.
    m_runtime.cancel(m_turnId);
}

void ChatSession::finishTurn(const QString& note, const QString& lastBlock, bool failed) {
    // Lo generado, tal cual; a la conversación va solo la respuesta, sin el
    // razonamiento: es lo que las plantillas esperan de un turno anterior.
    // El motor murió mientras se buscaba: lo pendiente de la web ya no se espera.
    m_tools.cancel();
    m_runningTools = false;
    m_messages.setActivity(m_answerRow, {});
    const QString raw = std::exchange(m_answerPrefix, {}) + lastBlock;
    const ModelInfo& model = m_runtime.model();
    QString answer = splitThinking(raw, model.thinkOpen, model.thinkClose, m_startsOpen, true).answer;
    QString why = note;
    if (m_turnTools) {
        const ToolCallScan scan = scanToolCalls(answer, model.tools, true);
        answer = scan.text.trimmed();
        // Quiso usar una herramienta y escribió mal la llamada: que se sepa por
        // qué no hay respuesta.
        if (answer.isEmpty() && scan.unreadable > 0 && why.isEmpty())
            why = tr("The model tried to use a tool but wrote the call wrong.");
        // Lo que dijo antes de sus llamadas forma parte de la respuesta.
        answer = withSaid(answer);
    }
    if (!raw.isEmpty())
        showAnswer(raw, true);
    if (!why.isEmpty())
        m_messages.setNote(m_answerRow, why);
    // Si el motor no llegó a procesar nada, ese mensaje no forma parte de la
    // conversación que tiene en el KV. Una respuesta cortada sí: la conserva,
    // y también las vueltas de herramientas que terminaron.
    const bool accepted = !(failed && raw.isEmpty() && m_toolRounds.isEmpty());
    if (accepted) {
        m_history.append(m_pendingUser);
        for (const QJsonValue& message : std::as_const(m_toolMessages))
            m_history.append(message);
        m_history.append(chatMessage(QStringLiteral("assistant"), answer));
        // Las imágenes de la conversación, el motor las tiene desde ahora.
        if (m_useTemplate && !failed)
            m_engineImages = imagesIn(m_history);
    }
    // Tras un fallo no se sabe qué quedó en el KV: el turno siguiente lo rehace.
    if (!m_useTemplate)
        m_synced = !failed;
    const qint64 userMessage = m_userMessage;
    saveTurn(accepted ? answer : m_messages.text(m_answerRow), why, accepted);
    // La memoria se entera del turno ya guardado; solo encola.
    if (m_memory && accepted && persistent() && userMessage != 0)
        m_memory->turnSaved(m_conversation, userMessage);
    resetTools();
    m_pendingUser = {};
    m_turnId.clear();
    m_answerRow = -1;
    m_stopRequested = false;
    if (m_state == State::Generating)
        setState(State::Ready);
}

}
