// ChatSession: las conversaciones guardadas. Abrir, borrar, renombrar y buscar,
// vaciar la de pantalla y cerrar en disco el turno en curso.
#include "hexcore/chat_session.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <utility>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "conversation_card.hpp"
#include "desk_intake.hpp"
#include "document_reader.hpp"
#include "plan_tool.hpp"

namespace hexcore {

using namespace detail;

void ChatSession::newConversation() {
    if (m_state == State::Ready)
        clearConversation();
}

void ChatSession::setMode(const QString& mode) {
    const QString wanted = mode == QLatin1String("agent") ? mode : QStringLiteral("chat");
    if (wanted == m_mode || busy())
        return;
    // Lo que hay en pantalla es del otro modo: se quita (en disco se queda).
    clearConversation();
    m_mode = wanted;
    reloadConversations();
    emit modeChanged();
}

void ChatSession::setStore(ConversationStore* store) {
    m_store = store;
    m_images.setStore(store);
    m_desk.setStore(store);
    m_desk.open(m_conversation);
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
    // La conversación trae su modo. Las herramientas no: son las que la
    // persona tiene encendidas ahora, para todas.
    const ConversationSummary kind = m_store->conversation(conversation);
    if (kind.mode != m_mode) {
        m_mode = kind.mode;
        reloadConversations();
        emit modeChanged();
    }
    for (const StoredDocument& document : m_store->attachedDocuments(conversation))
        keepDocument(document);
    // Lo que ya se compactó no se le vuelve a mandar: sigue con su última ficha.
    const QList<ConversationCard> cards = m_store->cards(conversation);
    const qint64 summarized = cards.isEmpty() ? 0 : cards.last().upTo;
    QVariantList sources;
    for (const StoredMessage& m : stored) {
        QStringList pictures;
        for (const QString& image : m.images)
            pictures.append(m_store->imagePath(image));
        QJsonArray papers;
        for (const StoredDocument& document : m.documents)
            papers.append(documentEntry(document.name, document.text, document.truncated, document.url));
        ChatEvent restored;
        restored.type = ChatEvent::Type::MessageRestored;
        restored.role = m.role;
        restored.text = m.text;
        restored.note = m.note;
        restored.images = pictures;
        restored.documents = documentLabels(papers);
        restored.id = m.id;
        tell(restored);
        const auto tellList = [this](ChatEvent::Type type, const QVariantList& items) {
            ChatEvent list;
            list.type = type;
            list.items = items;
            tell(list);
        };
        // Las fuentes de la web se enseñan con la respuesta a ese mensaje: las
        // páginas que leyó con las herramientas o, en una conversación de antes
        // de ellas, las que iban con la pregunta.
        const QJsonArray rounds = parseRounds(m.tools);
        m_documentReader->resume(rounds);
        m_planTool->resume(rounds);
        if (m.role == QLatin1String("assistant")) {
            tellList(ChatEvent::Type::Sources, std::exchange(sources, {}) + roundSources(rounds));
            tellList(ChatEvent::Type::Files, roundFiles(rounds));
            tellList(ChatEvent::Type::Cards, roundCards(rounds));
            tellList(ChatEvent::Type::Pictures, roundImages(rounds));
            tellList(ChatEvent::Type::ToolsUsed, roundUsage(rounds));
            tellList(ChatEvent::Type::Commands, roundCommands(rounds));
            for (const QJsonValue& round : rounds)
                for (const QJsonValue& call : round.toArray())
                    if (!call[QLatin1String("image")].toObject().isEmpty())
                        m_images.setLastImage(call[QLatin1String("image")].toObject());
        } else
            sources = sourceLabels(papers);
        if (std::any_of(cards.cbegin(), cards.cend(), [&](const ConversationCard& c) { return c.shownAfter == m.id; })) {
            ChatEvent compacted;
            compacted.type = ChatEvent::Type::Compacted;
            tell(compacted);
        }
        // Un turno que el modelo no llegó a procesar se enseña, pero no se le envía.
        if (m.inContext) {
            QJsonArray messages = roundMessages(rounds);
            QJsonObject last = chatMessage(m.role, m.text, pictures, papers);
            last.insert(QStringLiteral("id"), m.id);
            if (m.role == QLatin1String("user") && m.note == kNoticeNote)
                last.insert(QStringLiteral("notice"), true);
            if (!m.thinking.isEmpty())
                last.insert(QStringLiteral("reasoning_content"), m.thinking);
            messages.append(last);
            if (m.id <= summarized)
                m_trimmed += int(messages.size());
            else
                for (const QJsonValue& message : std::as_const(messages))
                    m_history.append(message);
        }
    }
    if (!cards.isEmpty()) {
        m_card = cards.last().text;
        m_compactions = int(cards.size());
        emit statsChanged();
    }
    m_synced = m_history.isEmpty();
    m_conversation = conversation;
    m_desk.open(conversation);
    emit conversationChanged();
}

// Un documento de esta conversación, para que el modelo pueda seguir leyéndolo.
void ChatSession::keepDocument(const StoredDocument& document) {
    // Lo que se le dio es el principio del entero, con un aviso detrás.
    const QString& whole = document.whole.isEmpty() ? document.text : document.whole;
    const auto same = std::mismatch(whole.cbegin(), whole.cend(), document.text.cbegin(), document.text.cend());
    m_documentReader->add(document.name, whole, same.first - whole.cbegin());
    if (const QString zip = detail::zipOfDescription(whole); !zip.isEmpty())
        m_zips.insert(document.name, zip);
}

void ChatSession::deleteConversation(qint64 conversation) {
    if (!persistent())
        return;
    if (conversation == m_conversation) {
        if (busy())
            return;
        clearConversation();
    }
    m_store->removeConversation(conversation);
    emit conversationRemoved(conversation);
    reloadConversations();
}

QString ChatSession::projectName() const {
    const QString title = persistent() && m_conversation > 0 ? m_store->conversation(m_conversation).title : QString();
    return title.trimmed().isEmpty() ? tr("Project") : title;
}

QVariantMap ChatSession::toDesk(const QVariantList& files) {
    QJsonArray works;
    for (const QVariant& file : files)
        works.append(QJsonObject::fromVariantMap(file.toMap()));
    const detail::DeskIntake done = detail::putOnDesk(&m_desk, works, projectName());
    return {{QStringLiteral("count"), int(done.names.size())},
            {QStringLiteral("folder"), done.folder},
            {QStringLiteral("error"), done.error}};
}

void ChatSession::unpackToDesk(const QString& zip) {
    const QString path = localPath(zip);
    const QPointer<ChatSession> self(this);
    QThreadPool::globalInstance()->start([self, path, home = Desk::homeFolder(), opened = m_desk.opened()] {
        const detail::Unpacked unpacked = detail::unpackZip(path, home);
        QMetaObject::invokeMethod(qApp, [self, path, opened, unpacked] {
            // Se cambió de conversación mientras tanto: esta ya no es su mesa.
            if (!self || self->m_desk.opened() != opened) {
                if (!unpacked.folder.isEmpty())
                    QDir(unpacked.folder).removeRecursively();
                return;
            }
            const detail::DeskIntake done = detail::putOnDesk(&self->m_desk, unpacked);
            const QString name = QFileInfo(path).fileName();
            emit self->zipOnDesk(!done.error.isEmpty() ? tr("%1 could not be unpacked: %2").arg(name, done.error)
                                 : done.names.isEmpty() ? tr("%1 has nothing to work on here. It is unpacked in %2")
                                                              .arg(name, done.folder)
                                                        : QString());
        }, Qt::QueuedConnection);
    });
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
        m_conversations.reload(m_store->conversations(m_mode));
    else
        m_conversations.reload(m_store->search(m_filter, m_mode));
}

// Deja la pantalla y el motor sin conversación. Lo guardado en disco no se toca.
void ChatSession::clearConversation() {
    // Con plantilla cada turno lleva el prompt entero y el motor tira lo que no
    // coincide: sin vaciarlo se queda las instrucciones, iguales en todas, y un
    // 35B no las vuelve a leer. Con imágenes sí se vacía: el motor solo compara
    // su marcador, y tomaría la de la conversación anterior por la de esta.
    m_cardTurn->drop(true);
    if (m_state == State::Ready && (!m_engine.usesTemplate() || m_engineSawImages))
        resetEngine();
    tell({});   // por defecto, `Cleared`
    m_history = {};
    m_images.forgetLastImage();
    m_documentReader->clear();
    m_zips.clear();
    m_planTool->clear();
    m_desk.open(0);
    m_turn.user = {};
    m_synced = true;
    m_engineImages = 0;
    m_trimmed = 0;
    m_compactions = 0;
    m_card.clear();
    m_contextUsed = 0;
    m_contextGuess = 0;
    m_charsPerToken = 0;
    m_lastPrefillReused = 0;
    m_tokensPerSecond = 0;
    m_memoryBlock.clear();
    m_memoryNote.clear();
    m_personalityBlock.clear();
    m_memoryFrozen = false;
    m_keepDesk = false;
    m_keepReader = false;
    emit statsChanged();
    if (m_conversation != 0) {
        m_conversation = 0;
        emit conversationChanged();
    }
}

// Cada vuelta, al cerrarse: la pregunta y lo dicho hasta ahora entran en el
// contexto con sus vueltas, y la respuesta sigue «interrumpida» hasta el final.
void ChatSession::saveProgress() {
    if (!persistent() || m_turn.answerMessage == 0 || m_turn.toolRounds.isEmpty())
        return;
    m_store->setTools(m_turn.answerMessage,
                      QString::fromUtf8(QJsonDocument(m_turn.toolRounds).toJson(QJsonDocument::Compact)));
    m_store->updateMessage(m_turn.answerMessage, withSaid(QString()), QStringLiteral("interrupted"), true);
    if (m_turn.userMessage != 0)
        m_store->setInContext(m_turn.userMessage, true);
    const QString failed = m_store->takeWriteError();
    if (!failed.isEmpty())
        setSaveError(failed);
}

void ChatSession::setSaveError(const QString& error) {
    if (error == m_saveError)
        return;
    m_saveError = error;
    emit saveErrorChanged();
}

// Cierra en disco el turno en curso. `accepted` false: el modelo no llegó a
// procesarlo, así que ni la pregunta ni la respuesta se le volverán a enviar.
void ChatSession::saveTurn(const QString& answer, const QString& note, bool accepted) {
    if (persistent() && m_turn.answerMessage != 0) {
        m_store->updateMessage(m_turn.answerMessage, answer, note, accepted);
        if (accepted && !m_turn.toolRounds.isEmpty())
            m_store->setTools(m_turn.answerMessage,
                              QString::fromUtf8(QJsonDocument(m_turn.toolRounds).toJson(QJsonDocument::Compact)));
        if (!accepted && m_turn.userMessage != 0)
            m_store->updateMessage(m_turn.userMessage, m_turn.user.value(QStringLiteral("content")).toString(),
                                   m_turn.user.contains(QLatin1String("notice")) ? QString(kNoticeNote) : QString(), false);
        else if (m_turn.userMessage != 0)
            m_store->setInContext(m_turn.userMessage, true);
        // Un fallo se dice; que esto fuera bien no borra el de antes (el
        // mensaje que no entró): eso lo hace el siguiente que entre.
        const QString failed = m_store->takeWriteError();
        if (!failed.isEmpty())
            setSaveError(failed);
    }
    m_turn.userMessage = 0;
    m_turn.answerMessage = 0;
}

}
