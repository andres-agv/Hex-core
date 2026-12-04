#include "hexcore/chat_session.hpp"

#include <QJsonArray>
#include <QJsonObject>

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
        emit modelChanged();
        setState(State::Ready);
    });
    connect(&m_runtime, &RuntimeClient::failed, this, [this](const QString& reason) {
        setState(State::Failed, reason);
    });
    connect(&m_runtime, &RuntimeClient::stopped, this, [this] {
        // Si el motor muere a media respuesta, que no se quede «generando» para siempre.
        if (m_state == State::Generating || m_state == State::Ready)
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
        emit statsChanged();
        const QString reason = event.value(QStringLiteral("finish_reason")).toString();
        const bool normal = reason == QLatin1String("eos") || reason == QLatin1String("stop");
        finishTurn(normal ? QString() : reason);
    });
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject&) {
        if (id == m_turnId)
            finishTurn(message.isEmpty() ? code : message);
    });
}

void ChatSession::start(const QString& runtimePath, const QString& modelPath) {
    if (m_state != State::Idle && m_state != State::Failed)
        return;
    setState(State::Loading);
    m_runtime.start(runtimePath, {QStringLiteral("--model"), modelPath});
}

void ChatSession::send(const QString& text) {
    const QString trimmed = text.trimmed();
    if (m_state != State::Ready || trimmed.isEmpty())
        return;
    const QJsonArray messages{QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                          {QStringLiteral("content"), trimmed}}};
    m_turnId = m_runtime.sendTurn(messages);
    if (m_turnId.isEmpty())
        return;
    m_stopRequested = false;
    m_messages.append(QStringLiteral("user"), trimmed);
    m_answerRow = m_messages.append(QStringLiteral("assistant"), {});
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
    m_contextUsed = 0;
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

void ChatSession::finishTurn(const QString& note) {
    if (!note.isEmpty())
        m_messages.setNote(m_answerRow, note);
    m_turnId.clear();
    m_answerRow = -1;
    m_stopRequested = false;
    if (m_state == State::Generating)
        setState(State::Ready);
}

}
