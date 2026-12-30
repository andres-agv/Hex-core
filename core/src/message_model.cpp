#include "hexcore/message_model.hpp"

#include <QUrl>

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
    case ThinkingRole: return m.thinking;
    case DocumentsRole: return m.documents;
    case ActivityRole: return m.activity;
    case ActivityKindRole: return m.activityKind;
    case SourcesRole: return m.sources;
    case FilesRole: return m.files;
    case CardsRole: return m.cards;
    case CommandsRole: return m.commands;
    case GeneratedRole: return m.generated;
    case ToolsUsedRole: return m.toolsUsed;
    case RememberedRole: return m.remembered;
    case CompactedRole: return m.compacted;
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
            {ThinkingRole, "thinking"}, {DocumentsRole, "documents"}, {ActivityRole, "activity"}, {ActivityKindRole, "activityKind"},
            {SourcesRole, "sources"}, {FilesRole, "files"}, {CardsRole, "cards"}, {CommandsRole, "commands"}, {GeneratedRole, "generated"}, {ToolsUsedRole, "toolsUsed"},
            {RememberedRole, "remembered"}, {CompactedRole, "compacted"}};
}

int MessageModel::append(const QString& role, const QString& text, const QString& note, const QStringList& images,
                         const QVariantList& documents) {
    const int row = int(m_messages.size());
    beginInsertRows({}, row, row);
    m_messages.append({role, text, note, images, {}, documents, {}, {}, {}});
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

void MessageModel::setActivity(int row, const QString& activity, const QString& kind) {
    if (row < 0 || row >= m_messages.size() ||
        (m_messages.at(row).activity == activity && m_messages.at(row).activityKind == kind))
        return;
    m_messages[row].activity = activity;
    m_messages[row].activityKind = kind;
    emit dataChanged(index(row), index(row), {ActivityRole, ActivityKindRole});
}

void MessageModel::setSources(int row, const QVariantList& sources) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].sources = sources;
    emit dataChanged(index(row), index(row), {SourcesRole});
}

void MessageModel::setToolsUsed(int row, const QVariantList& tools) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].toolsUsed = tools;
    emit dataChanged(index(row), index(row), {ToolsUsedRole});
}

void MessageModel::setFiles(int row, const QVariantList& files) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].files = files;
    emit dataChanged(index(row), index(row), {FilesRole});
}

void MessageModel::setCommands(int row, const QVariantList& commands) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].commands = commands;
    emit dataChanged(index(row), index(row), {CommandsRole});
}

void MessageModel::setCards(int row, const QVariantList& cards) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].cards = cards;
    emit dataChanged(index(row), index(row), {CardsRole});
}

void MessageModel::setGenerated(int row, const QVariantList& generated) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].generated = generated;
    emit dataChanged(index(row), index(row), {GeneratedRole});
}

void MessageModel::setNote(int row, const QString& note) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].note = note;
    emit dataChanged(index(row), index(row), {NoteRole});
}

void MessageModel::setCompacted(int row) {
    if (row < 0 || row >= m_messages.size())
        return;
    m_messages[row].compacted = true;
    emit dataChanged(index(row), index(row), {CompactedRole});
}

void MessageModel::setStoredId(int row, qint64 id) {
    if (row >= 0 && row < m_messages.size())
        m_messages[row].storedId = id;
}

void MessageModel::setRemembered(const QSet<qint64>& storedIds) {
    for (int row = 0; row < m_messages.size(); ++row) {
        Message& m = m_messages[row];
        const bool remembered = m.storedId > 0 && storedIds.contains(m.storedId);
        if (remembered == m.remembered)
            continue;
        m.remembered = remembered;
        emit dataChanged(index(row), index(row), {RememberedRole});
    }
}

void MessageModel::apply(const ChatEvent& event) {
    // Los eventos del turno hablan de la respuesta en curso: la última fila.
    const int answer = int(m_messages.size()) - 1;
    switch (event.type) {
    case ChatEvent::Type::Cleared:
        clear();
        break;
    case ChatEvent::Type::MessageRestored:
        setStoredId(append(event.role, event.text, event.note, event.images, event.documents), event.id);
        break;
    case ChatEvent::Type::TurnStarted:
        append(QStringLiteral("user"), event.text, event.note, event.images, event.documents);
        append(QStringLiteral("assistant"), {});
        break;
    case ChatEvent::Type::UserStored:
        setStoredId(answer - 1, event.id);
        break;
    case ChatEvent::Type::Text:
        setText(answer, event.text);
        break;
    case ChatEvent::Type::Thinking:
        setThinking(answer, event.text);
        break;
    case ChatEvent::Type::Activity:
        setActivity(answer, event.text, event.kind);
        break;
    case ChatEvent::Type::Sources:
        setSources(answer, event.items);
        break;
    case ChatEvent::Type::Files:
        setFiles(answer, event.items);
        break;
    case ChatEvent::Type::Cards:
        setCards(answer, event.items);
        break;
    case ChatEvent::Type::Pictures:
        setGenerated(answer, event.items);
        break;
    case ChatEvent::Type::ToolsUsed:
        setToolsUsed(answer, event.items);
        break;
    case ChatEvent::Type::Commands:
        setCommands(answer, event.items);
        break;
    case ChatEvent::Type::Compacted:
        // El turno en curso son las dos últimas filas: su mensaje y la respuesta.
        setCompacted(event.beforeTurn ? answer - 2 : answer);
        break;
    case ChatEvent::Type::TurnFinished:
        if (!event.note.isEmpty())
            setNote(answer, event.note);
        break;
    case ChatEvent::Type::ToolStarted:
    case ChatEvent::Type::ToolFinished:
        // No se pintan: la lista enseña la actividad y el resumen de herramientas.
        break;
    }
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
    case SnippetRole: return c.snippet;
    case PeriodRole: return int(c.pinned ? Pinned : periodOf(c.updatedAt, QDateTime::currentDateTime()));
    case PinnedRole: return c.pinned;
    }
    return {};
}

ConversationListModel::Period ConversationListModel::periodOf(const QDateTime& when, const QDateTime& now) {
    const qint64 days = when.toLocalTime().date().daysTo(now.toLocalTime().date());
    if (days <= 0)
        return Today;
    if (days == 1)
        return Yesterday;
    if (days <= 7)
        return LastWeek;
    if (days <= 30)
        return LastMonth;
    return Older;
}

QHash<int, QByteArray> ConversationListModel::roleNames() const {
    return {{IdRole, "conversationId"}, {TitleRole, "title"}, {UpdatedRole, "updatedAt"},
            {SnippetRole, "snippet"}, {PeriodRole, "period"}, {PinnedRole, "pinned"}};
}

void ConversationListModel::reload(const QList<ConversationSummary>& conversations) {
    beginResetModel();
    m_conversations = conversations;
    endResetModel();
}

}
