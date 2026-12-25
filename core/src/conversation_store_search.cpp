// ConversationStore: encontrar algo que se dijo hace tiempo (lo usa `recall`).
// El índice es una tabla FTS5 sin copia del texto (`content = 'messages'`), que
// mantienen al día unos disparadores dentro del propio fichero: borrar una
// conversación la saca del índice, también si la borra un Hex anterior.
#include "hexcore/conversation_store.hpp"

#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>
#include <cmath>

#include "text_fold.hpp"

namespace hexcore {

namespace {

const char* kIndex[] = {
    "CREATE VIRTUAL TABLE messages_fts USING fts5("
    " text, content = 'messages', content_rowid = 'id', tokenize = 'unicode61 remove_diacritics 2')",
    "CREATE TRIGGER messages_fts_added AFTER INSERT ON messages BEGIN"
    " INSERT INTO messages_fts(rowid, text) VALUES (new.id, new.text); END",
    "CREATE TRIGGER messages_fts_removed AFTER DELETE ON messages BEGIN"
    " INSERT INTO messages_fts(messages_fts, rowid, text) VALUES ('delete', old.id, old.text); END",
    "CREATE TRIGGER messages_fts_changed AFTER UPDATE OF text ON messages BEGIN"
    " INSERT INTO messages_fts(messages_fts, rowid, text) VALUES ('delete', old.id, old.text);"
    " INSERT INTO messages_fts(rowid, text) VALUES (new.id, new.text); END",
    "INSERT INTO messages_fts(messages_fts) VALUES ('rebuild')",
};

// Las fechas se guardan en este formato, que ordenado como texto va por fecha.
QString stamp(const QDateTime& when, const QString& none) {
    return when.isValid() ? when.toUTC().toString(Qt::ISODateWithMs) : none;
}

QDateTime parse(const QVariant& value) {
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

// Lo que se le pide al índice; vacío si no hay palabras.
QString matchText(const QStringList& beginnings, bool all) {
    QStringList terms;
    for (const QString& word : beginnings) {
        QString clean = detail::fold(word);
        clean.removeIf([](QChar c) { return !c.isLetterOrNumber(); });
        if (!clean.isEmpty())
            terms.append(QLatin1Char('"') + clean + QStringLiteral("\"*"));
    }
    return terms.join(all ? QStringLiteral(" AND ") : QStringLiteral(" OR "));
}

// Todas, y en plural o conjugadas solo las largas: «sol» no es «solución».
QString sayingText(const QStringList& words) {
    QStringList terms;
    for (const QString& word : words) {
        QString clean = detail::fold(word);
        clean.removeIf([](QChar c) { return !c.isLetterOrNumber() && c != QLatin1Char(' '); });
        if (!clean.trimmed().isEmpty())
            terms.append(QLatin1Char('"') + clean + (clean.size() > 4 && !clean.contains(QLatin1Char(' '))
                                                          ? QStringLiteral("\"*") : QStringLiteral("\"")));
    }
    return terms.join(QStringLiteral(" AND "));
}

// Un título sin acentos y con las palabras separadas por un espacio, también al
// principio y al final: así se mira si alguna empieza o es de una manera.
QString spacedTitle(const QString& title) {
    QString out = QLatin1Char(' ') + detail::fold(title) + QLatin1Char(' ');
    for (QChar& c : out)
        if (!c.isLetterOrNumber())
            c = QLatin1Char(' ');
    return out.simplified().prepend(QLatin1Char(' ')).append(QLatin1Char(' '));
}

// El mensaje de la persona al que pertenece `m`: él mismo o el que contesta.
const char* const kQuestion =
    "CASE m.role WHEN 'user' THEN m.id ELSE"
    " (SELECT MAX(u.id) FROM messages u WHERE u.conversation_id = c.id AND u.role = 'user' AND u.id < m.id) END";
const char* const kOpening = "(SELECT MIN(o.id) FROM messages o WHERE o.conversation_id = c.id)";

}

// Se añade sin subir `user_version`: un Hex anterior sigue abriendo el fichero.
// Si no se puede crear, las conversaciones van igual y solo falta el buscador.
void ConversationStore::prepareIndex() {
    m_indexed = false;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    QSqlQuery query(db);
    const auto exists = [&] {
        return query.exec(QStringLiteral("SELECT 1 FROM sqlite_master WHERE name = 'messages_fts'")) && query.next();
    };
    if (exists()) {
        m_indexed = true;
        return;
    }
    query.finish();
    if (!db.transaction())
        return;
    for (const char* statement : kIndex) {
        if (!query.exec(QString::fromLatin1(statement))) {
            query.finish();
            db.rollback();
            return;
        }
    }
    query.finish();
    m_indexed = db.commit();
}

QString ConversationStore::messageText(qint64 conversation, qint64 message) const {
    if (!isOpen())
        return {};
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT text FROM messages WHERE id = ? AND conversation_id = ? AND role = 'user'"));
    query.addBindValue(message);
    query.addBindValue(conversation);
    return query.exec() && query.next() ? query.value(0).toString() : QString();
}

QList<PastTalk> ConversationStore::talksAbout(const QStringList& beginnings, bool all, const TalkFilter& filter) const {
    QList<PastTalk> talks;
    if (!isOpen() || !m_indexed)
        return talks;
    const QString match = matchText(beginnings, all);
    if (match.isEmpty())
        return talks;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral(
        "SELECT c.id, c.title, c.created_at, %1, %2"
        " FROM messages_fts JOIN messages m ON m.id = messages_fts.rowid"
        " JOIN conversations c ON c.id = m.conversation_id"
        " WHERE messages_fts MATCH ? AND c.mode = 'chat' AND c.id <> ? AND m.created_at >= ? AND m.created_at < ?"
        " ORDER BY messages_fts.rank LIMIT ?").arg(QLatin1String(kOpening), QLatin1String(kQuestion)));
    query.addBindValue(match);
    query.addBindValue(filter.except);
    query.addBindValue(stamp(filter.from, QStringLiteral("0")));
    query.addBindValue(stamp(filter.to, QStringLiteral("9999")));
    query.addBindValue(filter.limit);
    if (!query.exec())
        return talks;
    QSet<qint64> seen;
    while (query.next()) {
        PastTalk talk;
        talk.conversation = query.value(0).toLongLong();
        talk.title = query.value(1).toString();
        talk.opened = parse(query.value(2));
        talk.opening = query.value(3).toLongLong();
        talk.question = query.value(4).toLongLong();
        // Salen la pregunta y su respuesta: es el mismo trozo.
        if (talk.question == 0 || seen.contains(talk.question))
            continue;
        seen.insert(talk.question);
        talks.append(talk);
    }
    if (!all)
        addTitled(talks, beginnings, filter);
    QSqlQuery text(QSqlDatabase::database(m_connection, false));
    text.prepare(QStringLiteral("SELECT id, role, text, created_at FROM messages"
                                " WHERE conversation_id = ? AND id >= ? ORDER BY id LIMIT 2"));
    for (PastTalk& talk : talks) {
        text.addBindValue(talk.conversation);
        text.addBindValue(talk.question);
        if (!text.exec())
            continue;
        while (text.next()) {
            if (text.value(0).toLongLong() == talk.question) {
                talk.asked = text.value(2).toString();
                talk.when = parse(text.value(3));
            } else if (text.value(1).toString() == QLatin1String("assistant")) {
                talk.answer = text.value(0).toLongLong();
                talk.answered = text.value(2).toString();
            }
        }
    }
    return talks;
}

// El título sale del primer mensaje, pero la persona lo puede cambiar: lo que
// puso ahí es como llama ella a esa charla, aunque no se dijera dentro.
void ConversationStore::addTitled(QList<PastTalk>& talks, const QStringList& beginnings,
                                  const TalkFilter& filter) const {
    QStringList starts;
    for (const QString& word : beginnings)
        starts.append(QLatin1Char(' ') + detail::fold(word));
    QSet<qint64> found;
    for (const PastTalk& talk : std::as_const(talks))
        found.insert(talk.question);
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT c.id, c.title, c.created_at, m.id FROM conversations c JOIN messages m ON m.id = %1"
        " WHERE c.mode = 'chat' AND c.id <> ? AND m.role = 'user' AND m.created_at >= ? AND m.created_at < ?"
        " ORDER BY c.id DESC").arg(QLatin1String(kOpening)));
    query.addBindValue(filter.except);
    query.addBindValue(stamp(filter.from, QStringLiteral("0")));
    query.addBindValue(stamp(filter.to, QStringLiteral("9999")));
    int added = 0;
    for (bool more = query.exec() && query.next(); more && added < filter.limit; more = query.next()) {
        const QString title = spacedTitle(query.value(1).toString());
        const auto says = [&](const QString& start) { return title.contains(start); };
        if (found.contains(query.value(3).toLongLong()) || !std::any_of(starts.cbegin(), starts.cend(), says))
            continue;
        PastTalk talk;
        talk.conversation = query.value(0).toLongLong();
        talk.title = query.value(1).toString();
        talk.opened = parse(query.value(2));
        talk.opening = talk.question = query.value(3).toLongLong();
        talks.append(talk);
        ++added;
    }
}

QList<double> ConversationStore::rarity(const QStringList& beginnings) const {
    QList<double> out(beginnings.size(), 1.0);
    if (!isOpen() || !m_indexed)
        return out;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    const double all = query.exec(QStringLiteral("SELECT COUNT(*) FROM messages")) && query.next()
                           ? query.value(0).toDouble() : 0;
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM messages_fts WHERE messages_fts MATCH ?"));
    for (qsizetype i = 0; i < beginnings.size(); ++i) {
        const QString match = matchText({beginnings.at(i)}, false);
        query.addBindValue(match);
        if (!match.isEmpty() && query.exec() && query.next()) {
            const double with = query.value(0).toDouble();
            out[i] = std::log(1.0 + (std::max(all, with) - with + 0.5) / (with + 0.5));
        }
    }
    return out;
}

QList<MessagePlace> ConversationStore::messagesSaying(const QStringList& words) const {
    QList<MessagePlace> places;
    const QString match = sayingText(words);
    if (!isOpen() || !m_indexed || match.isEmpty())
        return places;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.setForwardOnly(true);
    query.prepare(QStringLiteral(
        "SELECT DISTINCT %1, c.id FROM messages_fts JOIN messages m ON m.id = messages_fts.rowid"
        " JOIN conversations c ON c.id = m.conversation_id WHERE messages_fts MATCH ? AND c.mode = 'chat'")
                      .arg(QLatin1String(kQuestion)));
    query.addBindValue(match);
    QSet<qint64> found;
    for (bool more = query.exec() && query.next(); more; more = query.next())
        if (const qint64 message = query.value(0).toLongLong(); message > 0) {
            found.insert(message);
            places.append({message, query.value(1).toLongLong()});
        }
    // Y las que lo llevan en el título que les puso la persona: con su primer
    // mensaje se esconde también el título.
    QStringList parts;
    for (const QString& word : words)
        parts.append(QLatin1Char(' ') + detail::fold(word) +
                     (word.size() > 4 && !word.contains(QLatin1Char(' ')) ? QString() : QStringLiteral(" ")));
    for (bool more = query.exec(QStringLiteral("SELECT c.id, c.title, %1 FROM conversations c WHERE c.mode = 'chat'")
                                    .arg(QLatin1String(kOpening))) && query.next(); more; more = query.next()) {
        const QString title = spacedTitle(query.value(1).toString());
        const auto says = [&](const QString& part) { return title.contains(part); };
        if (const qint64 opening = query.value(2).toLongLong();
            opening > 0 && !found.contains(opening) && std::all_of(parts.cbegin(), parts.cend(), says))
            places.append({opening, query.value(0).toLongLong()});
    }
    return places;
}

QList<PastTalk> ConversationStore::talksOn(const TalkFilter& filter) const {
    QList<PastTalk> talks;
    if (!isOpen())
        return talks;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral(
        "SELECT c.id, c.title, c.created_at, %1, MIN(m.created_at) FROM messages m"
        " JOIN conversations c ON c.id = m.conversation_id"
        " WHERE m.role = 'user' AND c.mode = 'chat' AND c.id <> ? AND m.created_at >= ? AND m.created_at < ?"
        " GROUP BY c.id ORDER BY MAX(m.id) DESC LIMIT ?").arg(QLatin1String(kOpening)));
    query.addBindValue(filter.except);
    query.addBindValue(stamp(filter.from, QStringLiteral("0")));
    query.addBindValue(stamp(filter.to, QStringLiteral("9999")));
    query.addBindValue(filter.limit);
    if (!query.exec())
        return talks;
    while (query.next()) {
        PastTalk talk;
        talk.conversation = query.value(0).toLongLong();
        talk.title = query.value(1).toString();
        talk.opened = parse(query.value(2));
        talk.opening = query.value(3).toLongLong();
        talk.when = parse(query.value(4));
        talks.append(talk);
    }
    return talks;
}

}
