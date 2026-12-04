#include "hexcore/chat_session.hpp"

#include <QJsonArray>
#include <QJsonObject>

#include "hexcore/model_family.hpp"

namespace hexcore {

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

int MessageModel::append(const QString& role, const QString& text) {
    const int row = int(m_messages.size());
    beginInsertRows({}, row, row);
    m_messages.append({role, text, {}});
    endInsertRows();
    return row;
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

ChatSession::ChatSession(QObject* parent) : QObject(parent) {
    connect(&m_runtime, &RuntimeClient::ready, this, [this] {
        const ModelFamily family = modelFamily(m_runtime.model().architecture);
        if (m_runtime.model().chatTemplateBytes == 0) {
            becomeReady(false, QStringLiteral("el HNF no trae plantilla"));
        } else if (!family.known) {
            becomeReady(false, QStringLiteral("familia sin comprobar: ") + m_runtime.model().architecture);
        } else {
            // Aún no está listo para conversar: falta la plantilla.
            m_bosToken = family.bosToken;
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
        if (m_state != State::Idle && m_state != State::Failed)
            setState(State::Failed, tr("The engine stopped."));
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
    m_history = {};
    setState(State::Loading);
    m_runtime.start(runtimePath, QStringList{QStringLiteral("--model"), modelPath} + extraArguments);
}

void ChatSession::send(const QString& text) {
    const QString trimmed = text.trimmed();
    if (m_state != State::Ready || trimmed.isEmpty())
        return;
    const QJsonObject userMessage{{QStringLiteral("role"), QStringLiteral("user")},
                                  {QStringLiteral("content"), trimmed}};
    // Sin pensamiento visible todavía: se le pide a la plantilla y al motor.
    QJsonObject generation{{QStringLiteral("max_thinking_tokens"), 0}};
    QJsonArray payload{userMessage};
    QString renderError;
    if (m_useTemplate) {
        ChatTemplate::Inputs inputs;
        inputs.messages = m_history;
        inputs.messages.append(userMessage);
        inputs.bosToken = m_bosToken;
        inputs.extra = {{QStringLiteral("enable_thinking"), false}};
        QString prompt;
        if (m_template.render(inputs, &prompt, &renderError)) {
            payload = {QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                   {QStringLiteral("content"), prompt}}};
            generation.insert(QStringLiteral("preformatted"), true);
            // El prompt lleva la conversación entera; el motor salta lo que ya tiene.
            generation.insert(QStringLiteral("reuse_prefix"), true);
            // El cierre del turno lo pone la plantilla en el prompt siguiente.
            generation.insert(QStringLiteral("close_turn"), false);
        }
    }
    m_messages.append(QStringLiteral("user"), trimmed);
    m_answerRow = m_messages.append(QStringLiteral("assistant"), {});
    if (!renderError.isEmpty()) {
        // La plantilla rechazó esta conversación: se dice, no se envía otra cosa.
        m_messages.setNote(m_answerRow, renderError);
        m_answerRow = -1;
        return;
    }
    m_turnId = m_runtime.sendTurn(payload, generation);
    if (m_useTemplate)
        m_history.append(userMessage);
    m_stopRequested = false;
    setState(State::Generating);
}

void ChatSession::stop() {
    if (m_state != State::Generating || m_stopRequested)
        return;
    m_stopRequested = true;
    // Si el turno aún no está activo el motor lo rechaza; se repite en `turnStarted`.
    m_runtime.cancel(m_turnId);
}

void ChatSession::newConversation() {
    if (m_state != State::Ready)
        return;
    m_runtime.send({{QStringLiteral("type"), QStringLiteral("reset")},
                    {QStringLiteral("session"), QStringLiteral("0")}});
    m_messages.clear();
    m_history = {};
    m_contextUsed = 0;
    m_lastPrefillReused = 0;
    m_tokensPerSecond = 0;
    emit statsChanged();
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
    if (m_useTemplate) {
        if (failed && answer.isEmpty()) {
            // El motor no llegó a procesar nada: ese mensaje no forma parte de
            // la conversación que tiene en el KV.
            m_history.removeLast();
        } else {
            // También una respuesta cortada: es lo que el motor conserva.
            m_history.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")},
                                         {QStringLiteral("content"), answer}});
        }
    }
    m_turnId.clear();
    m_answerRow = -1;
    m_stopRequested = false;
    if (m_state == State::Generating)
        setState(State::Ready);
}

}
