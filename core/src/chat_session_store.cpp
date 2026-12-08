// ChatSession: las conversaciones guardadas. Abrir, borrar, renombrar y buscar,
// vaciar la de pantalla y cerrar en disco el turno en curso.
#include "hexcore/chat_session.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <utility>

#include "chat_messages.hpp"
#include "chat_tools.hpp"

namespace hexcore {

using namespace detail;

void ChatSession::newConversation() {
    if (m_state == State::Ready)
        clearConversation();
}

void ChatSession::setStore(ConversationStore* store) {
    m_store = store;
    reloadConversations();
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
    QVariantList sources;
    for (const StoredMessage& m : stored) {
        QStringList pictures;
        for (const QString& image : m.images)
            pictures.append(m_store->imagePath(image));
        QJsonArray papers;
        for (const StoredDocument& document : m.documents)
            papers.append(documentEntry(document.name, document.text, document.truncated, document.url));
        const int row = m_messages.append(m.role, m.text, m.note, pictures, documentLabels(papers));
        m_messages.setStoredId(row, m.id);
        // Las fuentes de la web se enseñan con la respuesta a ese mensaje: las
        // páginas que leyó con las herramientas o, en una conversación de antes
        // de ellas, las que iban con la pregunta.
        const QJsonArray rounds = parseRounds(m.tools);
        if (m.role == QLatin1String("assistant")) {
            m_messages.setSources(row, std::exchange(sources, {}) + roundSources(rounds));
            m_messages.setFiles(row, roundFiles(rounds));
            m_messages.setGenerated(row, roundImages(rounds));
            m_messages.setToolsUsed(row, roundUsage(rounds));
            for (const QJsonValue& round : rounds)
                for (const QJsonValue& call : round.toArray())
                    if (!call[QLatin1String("image")].toObject().isEmpty()) {
                        m_lastImage = call[QLatin1String("image")].toObject();
                        m_lastImagePath = generatedLabel(m_lastImage).value(QStringLiteral("path")).toString();
                    }
        } else
            sources = sourceLabels(papers);
        // Un turno que el modelo no llegó a procesar se enseña, pero no se le envía.
        if (m.inContext) {
            for (const QJsonValue& message : roundMessages(rounds))
                m_history.append(message);
            m_history.append(chatMessage(m.role, m.text, pictures, papers));
        }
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
    emit conversationRemoved(conversation);
    reloadConversations();
}

bool ChatSession::renameConversation(qint64 conversation, const QString& title) {
    if (!persistent() || !m_store->renameConversation(conversation, title.left(200)))
        return false;
    reloadConversations();
    return true;
}

bool ChatSession::pinConversation(qint64 conversation, bool pinned) {
    if (!persistent() || !m_store->pinConversation(conversation, pinned))
        return false;
    reloadConversations();
    return true;
}

void ChatSession::setConversationFilter(const QString& filter) {
    if (filter == m_filter)
        return;
    m_filter = filter;
    reloadConversations();
    emit conversationFilterChanged();
}

void ChatSession::reloadConversations() {
    if (!persistent())
        m_conversations.reload({});
    else if (m_filter.trimmed().isEmpty())
        m_conversations.reload(m_store->conversations());
    else
        m_conversations.reload(m_store->search(m_filter));
}

// Deja la pantalla y el motor sin conversación. Lo guardado en disco no se toca.
void ChatSession::clearConversation() {
    if (m_state == State::Ready)
        resetEngine();
    m_messages.clear();
    m_history = {};
    m_lastImagePath.clear();
    m_lastImage = {};
    m_pendingUser = {};
    m_synced = true;
    m_engineImages = 0;
    m_trimmed = 0;
    m_compactions = 0;
    m_contextUsed = 0;
    m_lastPrefillReused = 0;
    m_tokensPerSecond = 0;
    m_memoryBlock.clear();
    m_memoryNote.clear();
    m_personalityBlock.clear();
    m_memoryFrozen = false;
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
        if (accepted && !m_toolRounds.isEmpty())
            m_store->setTools(m_answerMessage,
                              QString::fromUtf8(QJsonDocument(m_toolRounds).toJson(QJsonDocument::Compact)));
        if (!accepted && m_userMessage != 0)
            m_store->updateMessage(m_userMessage, m_pendingUser.value(QStringLiteral("content")).toString(),
                                   {}, false);
    }
    m_userMessage = 0;
    m_answerMessage = 0;
}

}
