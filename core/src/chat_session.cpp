#include "hexcore/chat_session.hpp"

#include "hexcore/thinking.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>

#include "hexcore/image.hpp"

#include <utility>


namespace hexcore {

namespace {
// Tope de la respuesta mientras no haya ajustes.
// Una respuesta que llega al tope de un tramo se sigue sola, hasta este número de tramos.
const int kMaxBlocks = 4;

// El título de una conversación: el principio de su primer mensaje, en una línea.
QString titleFor(const QString& firstMessage) {
    const QString line = firstMessage.simplified();
    return line.size() <= 60 ? line : line.left(59) + QChar(0x2026);
}

// Un mensaje de la conversación tal como se lleva aquí: el texto en `content` y,
// si lo acompañan imágenes, las rutas de sus ficheros en `images`.
QJsonObject chatMessage(const QString& role, const QString& content, const QStringList& images = {}) {
    QJsonObject message{{QStringLiteral("role"), role}, {QStringLiteral("content"), content}};
    if (!images.isEmpty())
        message.insert(QStringLiteral("images"), QJsonArray::fromStringList(images));
    return message;
}

QStringList imagesOf(const QJsonValue& message) {
    QStringList images;
    for (const QJsonValue& image : message.toObject().value(QStringLiteral("images")).toArray())
        images.append(image.toString());
    return images;
}

int imagesIn(const QJsonArray& messages) {
    int count = 0;
    for (const QJsonValue& message : messages)
        count += int(message.toObject().value(QStringLiteral("images")).toArray().size());
    return count;
}

// Los mensajes como los espera una plantilla de chat: el contenido es texto o,
// con imágenes, una lista de partes con las imágenes delante. Dónde va cada
// marcador y cuál es lo decide la plantilla del modelo.
QJsonArray forTemplate(const QJsonArray& messages) {
    QJsonArray out;
    for (const QJsonValue& value : messages) {
        QJsonObject message = value.toObject();
        const int images = int(message.take(QStringLiteral("images")).toArray().size());
        if (images > 0) {
            QJsonArray parts;
            for (int i = 0; i < images; ++i)
                parts.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("image")}});
            parts.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                     {QStringLiteral("text"), message.value(QStringLiteral("content"))}});
            message.insert(QStringLiteral("content"), parts);
        }
        out.append(message);
    }
    return out;
}

// Los mensajes para que formatee el motor: solo papel y texto.
QJsonArray forEngine(const QJsonArray& messages) {
    QJsonArray out;
    for (const QJsonValue& value : messages) {
        QJsonObject message = value.toObject();
        message.remove(QStringLiteral("images"));
        out.append(message);
    }
    return out;
}

QString localPath(const QString& pathOrUrl) {
    return pathOrUrl.startsWith(QLatin1String("file:")) ? QUrl(pathOrUrl).toLocalFile() : pathOrUrl;
}
}

int MessageModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : int(m_messages.size());
}

QVariant MessageModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_messages.size())
        return {};
    const Message& m = m_messages.at(index.row());
    switch (role) {
    case RoleRole: return m.role;
    case TextRole: return m.text;
    case NoteRole: return m.note;
    case ThinkingRole: return m.thinking;
    case ImagesRole: {
        QStringList urls;
        for (const QString& image : m.images)
            urls.append(QUrl::fromLocalFile(image).toString());
        return urls;
    }
    }
    return {};
}

QHash<int, QByteArray> MessageModel::roleNames() const {
    return {{RoleRole, "role"}, {TextRole, "text"}, {NoteRole, "note"}, {ImagesRole, "images"},
            {ThinkingRole, "thinking"}};
}

int MessageModel::append(const QString& role, const QString& text, const QString& note, const QStringList& images) {
    const int row = int(m_messages.size());
    beginInsertRows({}, row, row);
    m_messages.append({role, text, note, images, {}});
    endInsertRows();
    return row;
}

QString MessageModel::text(int row) const {
    return row >= 0 && row < m_messages.size() ? m_messages.at(row).text : QString();
}

void MessageModel::setText(int row, const QString& text) {
    if (row < 0 || row >= m_messages.size() || m_messages.at(row).text == text)
        return;
    m_messages[row].text = text;
    emit dataChanged(index(row), index(row), {TextRole});
}

void MessageModel::setThinking(int row, const QString& thinking) {
    if (row < 0 || row >= m_messages.size() || m_messages.at(row).thinking == thinking)
        return;
    m_messages[row].thinking = thinking;
    emit dataChanged(index(row), index(row), {ThinkingRole});
}

void MessageModel::setNote(int row, const QString& note) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].note = note;
    emit dataChanged(index(row), index(row), {NoteRole});
}

void MessageModel::clear() {
    beginResetModel();
    m_messages.clear();
    endResetModel();
}

int ConversationListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : int(m_conversations.size());
}

QVariant ConversationListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_conversations.size())
        return {};
    const ConversationSummary& c = m_conversations.at(index.row());
    switch (role) {
    case IdRole: return c.id;
    case TitleRole: return c.title;
    case UpdatedRole: return c.updatedAt;
    }
    return {};
}

QHash<int, QByteArray> ConversationListModel::roleNames() const {
    return {{IdRole, "conversationId"}, {TitleRole, "title"}, {UpdatedRole, "updatedAt"}};
}

void ConversationListModel::reload(const QList<ConversationSummary>& conversations) {
    beginResetModel();
    m_conversations = conversations;
    endResetModel();
}

ChatSession::ChatSession(QObject* parent) : QObject(parent) {
    connect(&m_runtime, &RuntimeClient::ready, this, [this] {
        if (m_runtime.model().chatTemplateBytes == 0) {
            becomeReady(false, QStringLiteral("el HNF no trae plantilla"));
        } else if (!m_runtime.model().announcesTokens) {
            becomeReady(false, QStringLiteral("el motor no anuncia los tokens de la plantilla (es anterior a ese cambio)"));
        } else {
            // Aún no está listo para conversar: falta la plantilla.
            m_templateRequest = m_runtime.requestChatTemplate();
            emit modelChanged();
        }
    });
    connect(&m_runtime, &RuntimeClient::chatTemplateReceived, this,
            [this](const QString& id, const QString& source) {
        if (id != m_templateRequest)
            return;
        m_templateRequest.clear();
        QString error;
        const bool ok = m_template.load(source, &error);
        becomeReady(ok, ok ? QString() : QStringLiteral("la plantilla del HNF no se pudo interpretar: ") + error);
    });
    connect(&m_runtime, &RuntimeClient::failed, this, [this](const QString& reason) {
        // El motor que se está cerrando para lanzar otro no cuenta como fallo.
        if (!m_restarting)
            setState(State::Failed, reason);
    });
    connect(&m_runtime, &RuntimeClient::stopped, this, [this] {
        if (m_restarting) {
            m_restarting = false;
            setState(State::Idle);
            start(m_nextRuntime, m_nextModel, m_nextArguments);
            return;
        }
        // Si el motor muere a media respuesta, que no se quede «generando» para siempre.
        if (m_state == State::Idle || m_state == State::Failed)
            return;
        const bool midTurn = m_state == State::Generating;
        setState(State::Failed, tr("The engine stopped."));
        // El turno que estaba en curso se cierra con lo que llegó a decir.
        if (midTurn)
            finishTurn(m_error, m_rawBlock, true);
    });
    connect(&m_runtime, &RuntimeClient::turnStarted, this, [this](const QString& id) {
        // La cancelación solo vale sobre el turno activo: si se pidió antes de
        // que el motor lo activara, se envía ahora.
        if (id == m_turnId && m_stopRequested)
            m_runtime.cancel(id);
    });
    connect(&m_runtime, &RuntimeClient::textDelta, this, [this](const QString& id, const QString& text) {
        if (id != m_turnId)
            return;
        m_rawBlock += text;
        showAnswer(m_answerPrefix + m_rawBlock, false);
    });
    connect(&m_runtime, &RuntimeClient::turnCompleted, this,
            [this](const QString& id, const QJsonObject& event) {
        if (id != m_turnId)
            return;
        dropAttachments();
        m_contextUsed = event.value(QStringLiteral("model_state")).toObject()
                            .value(QStringLiteral("cache_position")).toInt();
        m_tokensPerSecond = event.value(QStringLiteral("timings")).toObject()
                                .value(QStringLiteral("tokens_per_second")).toDouble();
        m_lastPrefillReused = event.value(QStringLiteral("usage")).toObject()
                                  .value(QStringLiteral("prefill_reused")).toInt();
        emit statsChanged();
        const QString reason = event.value(QStringLiteral("finish_reason")).toString();
        const bool normal = reason == QLatin1String("eos") || reason == QLatin1String("stop");
        const QString visible = event.value(QStringLiteral("visible_text")).toString();
        if (!continueAnswer(reason, visible))
            finishTurn(normal ? QString() : reason, visible, false);
    });
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject& event) {
        if (id == m_templateRequest) {
            m_templateRequest.clear();
            becomeReady(false, message.isEmpty() ? code : message);
        } else if (id == m_turnId) {
            dropAttachments();
            // La cuenta de imágenes que el motor tiene no era la buena: se vacía y
            // se le dan todas otra vez. Una sola vez por mensaje.
            if (code == QLatin1String("image_marker_mismatch") && m_useTemplate && !m_stopRequested &&
                !m_imagesRetried) {
                m_imagesRetried = true;
                resetEngine();
                m_engineImages = 0;
                dispatchTurn();
                return;
            }
            // No cabía: se sueltan los turnos más antiguos y se repite el mismo turno.
            if (code == QLatin1String("context_full") && !m_stopRequested && dropOldest()) {
                dispatchTurn();
                return;
            }
            finishTurn(message.isEmpty() ? code : message,
                       event.value(QStringLiteral("visible_text")).toString(), true);
        }
    });
}

void ChatSession::start(const QString& runtimePath, const QString& modelPath,
                        const QStringList& extraArguments) {
    if (m_state != State::Idle && m_state != State::Failed)
        return;
    m_useTemplate = false;
    m_templateNote.clear();
    // Lo que haya en pantalla se conserva: el motor nuevo empieza vacío y el
    // primer turno le lleva la conversación entera.
    m_synced = m_history.isEmpty();
    m_engineImages = 0;
    m_contextUsed = 0;
    setState(State::Loading);
    m_runtime.start(runtimePath, QStringList{QStringLiteral("--model"), modelPath} + extraArguments);
}

void ChatSession::restart(const QString& runtimePath, const QString& modelPath,
                          const QStringList& extraArguments) {
    if (m_state == State::Generating)
        return;
    if (!m_runtime.running()) {
        setState(State::Idle);
        start(runtimePath, modelPath, extraArguments);
        return;
    }
    // El nuevo se lanza cuando el anterior haya soltado la memoria.
    m_restarting = true;
    m_nextRuntime = runtimePath;
    m_nextModel = modelPath;
    m_nextArguments = extraArguments;
    setState(State::Loading);
    m_runtime.shutdown();
}

void ChatSession::send(const QString& text, const QStringList& images) {
    const QString trimmed = text.trimmed();
    if (m_state != State::Ready || (trimmed.isEmpty() && images.isEmpty()))
        return;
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
    m_pendingUser = chatMessage(QStringLiteral("user"), trimmed, pictures);
    m_messages.append(QStringLiteral("user"), trimmed, {}, pictures);
    m_answerRow = m_messages.append(QStringLiteral("assistant"), {});
    m_stopRequested = false;
    m_imagesRetried = false;
    m_turnLevel = canThink() ? m_thinkingLevel : 0;
    m_answerPrefix.clear();
    m_blocks = 1;
    m_rebuilt = false;
    if (persistent()) {
        // La conversación se crea en disco con su primer mensaje, no antes.
        if (m_conversation == 0) {
            m_conversation = m_store->createConversation(
                titleFor(trimmed.isEmpty() ? tr("Image") : trimmed), architecture());
            emit conversationChanged();
        }
        m_userMessage = m_store->appendMessage(m_conversation, QStringLiteral("user"), trimmed, stored);
        m_answerMessage = m_store->appendMessage(m_conversation, QStringLiteral("assistant"), {});
        m_conversations.reload(m_store->conversations());
    }
    // Mejor recortar antes que quedarse sin sitio a media respuesta.
    if (m_contextUsed + headroom() > contextLength())
        dropOldest();
    dispatchTurn();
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

void ChatSession::setThinkingLevel(int level) {
    level = qBound(0, level, 3);
    if (level == m_thinkingLevel)
        return;
    m_thinkingLevel = level;
    emit thinkingLevelChanged();
}

// Pone en pantalla lo generado hasta ahora, con el razonamiento aparte.
void ChatSession::showAnswer(const QString& raw, bool final) {
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(raw, model.thinkOpen, model.thinkClose, m_startsOpen, final);
    m_messages.setThinking(m_answerRow, parts.thinking);
    m_messages.setText(m_answerRow, parts.answer);
}

void ChatSession::dispatchTurn() {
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
        m_messages.setNote(m_answerRow, why);
        saveTurn({}, why, false);
        m_answerRow = -1;
        m_pendingUser = {};
        if (m_state == State::Generating)
            setState(State::Ready);
    };
    const auto upload = [this](const QString& path, QString* why) {
        RgbImage image;
        if (!loadRgbImage(path, &image, why))
            return false;
        m_attachments.append(m_runtime.sendImage(image.pixels, image.width, image.height, image.stride));
        return true;
    };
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
                                                 message.value(QStringLiteral("content")).toString(), images));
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
        inputs.messages = forTemplate(m_history);
        inputs.messages.append(forTemplate({m_pendingUser}).first());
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
        const ModelInfo& model = m_runtime.model();
        m_startsOpen = think && !model.thinkOpen.isEmpty() && prompt.trimmed().endsWith(model.thinkOpen);
        if (splitThinking(m_answerPrefix, model.thinkOpen, model.thinkClose, m_startsOpen, true).open)
            generation.insert(QStringLiteral("thinking_open"), true);
        // Lo que el modelo llevaba dicho de esta respuesta, si se está siguiendo.
        payload = {chatMessage(QStringLiteral("user"), prompt + m_answerPrefix)};
        generation.insert(QStringLiteral("preformatted"), true);
        // El prompt lleva la conversación entera; el motor salta lo que ya tiene.
        generation.insert(QStringLiteral("reuse_prefix"), true);
        // El cierre del turno lo pone la plantilla en el prompt siguiente.
        generation.insert(QStringLiteral("close_turn"), false);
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
               900 * message.toObject().value(QStringLiteral("images")).toArray().size();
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
    m_stopRequested = true;
    // Si el turno aún no está activo el motor lo rechaza; se repite en `turnStarted`.
    m_runtime.cancel(m_turnId);
}

void ChatSession::newConversation() {
    if (m_state == State::Ready)
        clearConversation();
}

void ChatSession::setStore(ConversationStore* store) {
    m_store = store;
    m_conversations.reload(persistent() ? m_store->conversations() : QList<ConversationSummary>());
    emit storeChanged();
}

void ChatSession::openConversation(qint64 conversation) {
    if (!persistent() || conversation == m_conversation ||
        m_state == State::Loading || m_state == State::Generating)
        return;
    const QList<StoredMessage> stored = m_store->messages(conversation);
    if (stored.isEmpty())
        return;
    clearConversation();
    for (const StoredMessage& m : stored) {
        QStringList pictures;
        for (const QString& image : m.images)
            pictures.append(m_store->imagePath(image));
        m_messages.append(m.role, m.text, m.note, pictures);
        // Un turno que el modelo no llegó a procesar se enseña, pero no se le envía.
        if (m.inContext)
            m_history.append(chatMessage(m.role, m.text, pictures));
    }
    m_synced = m_history.isEmpty();
    m_conversation = conversation;
    emit conversationChanged();
}

void ChatSession::deleteConversation(qint64 conversation) {
    if (!persistent())
        return;
    if (conversation == m_conversation) {
        if (m_state == State::Generating)
            return;
        clearConversation();
    }
    m_store->removeConversation(conversation);
    m_conversations.reload(m_store->conversations());
}

void ChatSession::resetEngine() {
    m_runtime.send({{QStringLiteral("type"), QStringLiteral("reset")},
                    {QStringLiteral("session"), QStringLiteral("0")}});
}

// Deja la pantalla y el motor sin conversación. Lo guardado en disco no se toca.
void ChatSession::clearConversation() {
    if (m_state == State::Ready)
        resetEngine();
    m_messages.clear();
    m_history = {};
    m_pendingUser = {};
    m_synced = true;
    m_engineImages = 0;
    m_trimmed = 0;
    m_compactions = 0;
    m_contextUsed = 0;
    m_lastPrefillReused = 0;
    m_tokensPerSecond = 0;
    emit statsChanged();
    if (m_conversation != 0) {
        m_conversation = 0;
        emit conversationChanged();
    }
}

// Cierra en disco el turno en curso. `accepted` false: el modelo no llegó a
// procesarlo, así que ni la pregunta ni la respuesta se le volverán a enviar.
void ChatSession::saveTurn(const QString& answer, const QString& note, bool accepted) {
    if (persistent() && m_answerMessage != 0) {
        m_store->updateMessage(m_answerMessage, answer, note, accepted);
        if (!accepted && m_userMessage != 0)
            m_store->updateMessage(m_userMessage, m_pendingUser.value(QStringLiteral("content")).toString(),
                                   {}, false);
    }
    m_userMessage = 0;
    m_answerMessage = 0;
}

void ChatSession::setState(State state, const QString& error) {
    if (m_state == state && m_error == error)
        return;
    m_state = state;
    m_error = error;
    emit stateChanged();
}

void ChatSession::becomeReady(bool useTemplate, const QString& note) {
    m_useTemplate = useTemplate;
    m_templateNote = note;
    emit modelChanged();
    setState(State::Ready);
}

void ChatSession::finishTurn(const QString& note, const QString& lastBlock, bool failed) {
    // Lo generado, tal cual; a la conversación va solo la respuesta, sin el
    // razonamiento: es lo que las plantillas esperan de un turno anterior.
    const QString raw = std::exchange(m_answerPrefix, {}) + lastBlock;
    const ModelInfo& model = m_runtime.model();
    const QString answer = splitThinking(raw, model.thinkOpen, model.thinkClose, m_startsOpen, true).answer;
    if (!raw.isEmpty())
        showAnswer(raw, true);
    if (!note.isEmpty())
        m_messages.setNote(m_answerRow, note);
    // Si el motor no llegó a procesar nada, ese mensaje no forma parte de la
    // conversación que tiene en el KV. Una respuesta cortada sí: la conserva.
    const bool accepted = !(failed && raw.isEmpty());
    if (accepted) {
        m_history.append(m_pendingUser);
        m_history.append(chatMessage(QStringLiteral("assistant"), answer));
        // Las imágenes de la conversación, el motor las tiene desde ahora.
        if (m_useTemplate && !failed)
            m_engineImages = imagesIn(m_history);
    }
    // Tras un fallo no se sabe qué quedó en el KV: el turno siguiente lo rehace.
    if (!m_useTemplate)
        m_synced = !failed;
    saveTurn(accepted ? answer : m_messages.text(m_answerRow), note, accepted);
    m_pendingUser = {};
    m_turnId.clear();
    m_answerRow = -1;
    m_stopRequested = false;
    if (m_state == State::Generating)
        setState(State::Ready);
}

}
