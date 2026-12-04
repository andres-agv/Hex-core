#include "hexcore/chat_session.hpp"

#include <QJsonArray>
#include <QJsonObject>

#include <utility>


namespace hexcore {

namespace {
// Tope de la respuesta mientras no haya ajustes.
const int kMaxVisibleTokens = 1024;

// El título de una conversación: el principio de su primer mensaje, en una línea.
QString titleFor(const QString& firstMessage) {
    const QString line = firstMessage.simplified();
    return line.size() <= 60 ? line : line.left(59) + QChar(0x2026);
}

QJsonObject chatMessage(const QString& role, const QString& content) {
    return {{QStringLiteral("role"), role}, {QStringLiteral("content"), content}};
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
    }
    return {};
}

QHash<int, QByteArray> MessageModel::roleNames() const {
    return {{RoleRole, "role"}, {TextRole, "text"}, {NoteRole, "note"}};
}

int MessageModel::append(const QString& role, const QString& text, const QString& note) {
    const int row = int(m_messages.size());
    beginInsertRows({}, row, row);
    m_messages.append({role, text, note});
    endInsertRows();
    return row;
}

QString MessageModel::text(int row) const {
    return row >= 0 && row < m_messages.size() ? m_messages.at(row).text : QString();
}

void MessageModel::appendText(int row, const QString& text) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].text += text;
    emit dataChanged(index(row), index(row), {TextRole});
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
        setState(State::Failed, reason);
    });
    connect(&m_runtime, &RuntimeClient::stopped, this, [this] {
        // Si el motor muere a media respuesta, que no se quede «generando» para siempre.
        if (m_state == State::Idle || m_state == State::Failed)
            return;
        const bool midTurn = m_state == State::Generating;
        setState(State::Failed, tr("The engine stopped."));
        // El turno que estaba en curso se cierra con lo que llegó a decir.
        if (midTurn)
            finishTurn(m_error, m_messages.text(m_answerRow), true);
    });
    connect(&m_runtime, &RuntimeClient::turnStarted, this, [this](const QString& id) {
        // La cancelación solo vale sobre el turno activo: si se pidió antes de
        // que el motor lo activara, se envía ahora.
        if (id == m_turnId && m_stopRequested)
            m_runtime.cancel(id);
    });
    connect(&m_runtime, &RuntimeClient::textDelta, this, [this](const QString& id, const QString& text) {
        if (id == m_turnId)
            m_messages.appendText(m_answerRow, text);
    });
    connect(&m_runtime, &RuntimeClient::turnCompleted, this,
            [this](const QString& id, const QJsonObject& event) {
        if (id != m_turnId)
            return;
        m_contextUsed = event.value(QStringLiteral("model_state")).toObject()
                            .value(QStringLiteral("cache_position")).toInt();
        m_tokensPerSecond = event.value(QStringLiteral("timings")).toObject()
                                .value(QStringLiteral("tokens_per_second")).toDouble();
        m_lastPrefillReused = event.value(QStringLiteral("usage")).toObject()
                                  .value(QStringLiteral("prefill_reused")).toInt();
        emit statsChanged();
        const QString reason = event.value(QStringLiteral("finish_reason")).toString();
        const bool normal = reason == QLatin1String("eos") || reason == QLatin1String("stop");
        finishTurn(normal ? QString() : reason, event.value(QStringLiteral("visible_text")).toString(), false);
    });
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject& event) {
        if (id == m_templateRequest) {
            m_templateRequest.clear();
            becomeReady(false, message.isEmpty() ? code : message);
        } else if (id == m_turnId) {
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
    m_contextUsed = 0;
    setState(State::Loading);
    m_runtime.start(runtimePath, QStringList{QStringLiteral("--model"), modelPath} + extraArguments);
}

void ChatSession::send(const QString& text) {
    const QString trimmed = text.trimmed();
    if (m_state != State::Ready || trimmed.isEmpty())
        return;
    m_pendingUser = chatMessage(QStringLiteral("user"), trimmed);
    m_messages.append(QStringLiteral("user"), trimmed);
    m_answerRow = m_messages.append(QStringLiteral("assistant"), {});
    m_stopRequested = false;
    if (persistent()) {
        // La conversación se crea en disco con su primer mensaje, no antes.
        if (m_conversation == 0) {
            m_conversation = m_store->createConversation(titleFor(trimmed), architecture());
            emit conversationChanged();
        }
        m_userMessage = m_store->appendMessage(m_conversation, QStringLiteral("user"), trimmed);
        m_answerMessage = m_store->appendMessage(m_conversation, QStringLiteral("assistant"), {});
        m_conversations.reload(m_store->conversations());
    }
    // Mejor recortar antes que quedarse sin sitio a media respuesta.
    const int headroom = qMin(contextLength() / 2, kMaxVisibleTokens + 512);
    if (m_contextUsed + headroom > contextLength())
        dropOldest();
    dispatchTurn();
}

void ChatSession::dispatchTurn() {
    // Sin pensamiento visible todavía: se le pide a la plantilla y al motor.
    QJsonObject generation{{QStringLiteral("max_thinking_tokens"), 0},
                           {QStringLiteral("max_visible_tokens"), kMaxVisibleTokens}};
    QJsonArray payload{m_pendingUser};
    if (m_useTemplate) {
        ChatTemplate::Inputs inputs;
        inputs.messages = m_history;
        inputs.messages.append(m_pendingUser);
        inputs.bosToken = m_runtime.model().bosToken;
        inputs.eosToken = m_runtime.model().eosToken;
        inputs.extra = {{QStringLiteral("enable_thinking"), false}};
        QString prompt, renderError;
        if (!m_template.render(inputs, &prompt, &renderError)) {
            // La plantilla rechazó esta conversación: se dice, no se envía otra cosa.
            m_messages.setNote(m_answerRow, renderError);
            saveTurn({}, renderError, false);
            m_answerRow = -1;
            m_pendingUser = {};
            if (m_state == State::Generating)
                setState(State::Ready);
            return;
        }
        payload = {chatMessage(QStringLiteral("user"), prompt)};
        generation.insert(QStringLiteral("preformatted"), true);
        // El prompt lleva la conversación entera; el motor salta lo que ya tiene.
        generation.insert(QStringLiteral("reuse_prefix"), true);
        // El cierre del turno lo pone la plantilla en el prompt siguiente.
        generation.insert(QStringLiteral("close_turn"), false);
    } else if (!m_synced) {
        // El motor no tiene esta conversación (se acaba de reabrir, se recortó o
        // un turno falló): se vacía y se le da entera, con el mensaje nuevo al final.
        resetEngine();
        payload = m_history;
        payload.append(m_pendingUser);
    }
    m_turnId = m_runtime.sendTurn(payload, generation);
    setState(State::Generating);
}

// Quita del principio los turnos más antiguos hasta dejar la conversación en la
// mitad del contexto, la misma regla que helios_server. Siguen en pantalla. El
// tamaño de cada turno se estima por sus caracteres, con la proporción que da
// lo que ya hay en el KV. Devuelve false si no queda nada que quitar.
bool ChatSession::dropOldest() {
    const auto chars = [](const QJsonValue& message) {
        return message.toObject().value(QStringLiteral("content")).toString().size() + 16;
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
    double left = double(held + chars(m_pendingUser));
    int count = 0;
    while (count < old && (count == 0 || left > budget))
        left -= chars(m_history.at(sys + count++));
    // Lo que queda empieza por un mensaje de la persona.
    while (count < old && role(m_history.at(sys + count)) != QLatin1String("user"))
        ++count;
    for (int i = 0; i < count; ++i)
        m_history.removeAt(sys);
    m_trimmed += count;
    m_synced = false;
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
        m_messages.append(m.role, m.text, m.note);
        // Un turno que el modelo no llegó a procesar se enseña, pero no se le envía.
        if (m.inContext)
            m_history.append(chatMessage(m.role, m.text));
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
    m_trimmed = 0;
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

void ChatSession::finishTurn(const QString& note, const QString& answer, bool failed) {
    if (!note.isEmpty())
        m_messages.setNote(m_answerRow, note);
    // Si el motor no llegó a procesar nada, ese mensaje no forma parte de la
    // conversación que tiene en el KV. Una respuesta cortada sí: la conserva.
    const bool accepted = !(failed && answer.isEmpty());
    if (accepted) {
        m_history.append(m_pendingUser);
        m_history.append(chatMessage(QStringLiteral("assistant"), answer));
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
