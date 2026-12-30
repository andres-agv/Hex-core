// ConversationStore: lo que hace falta para seguir una conversación larga donde
// iba: las fichas que resumen lo que ya no se le manda al modelo y lo que él
// razonó en cada respuesta.
#include "hexcore/conversation_store.hpp"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QVariant>

namespace hexcore {

namespace {
QString text(const QString& value) {
    return value.isNull() ? QStringLiteral("") : value;
}
}

// Se añaden sin subir la versión del fichero (2026-12-30): un Hex anterior no las
// mira y lo sigue abriendo; manda la conversación entera y recorta como antes.
bool ConversationStore::prepareCards(QString* why) {
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    QSqlQuery query(db);
    const bool ok =
        query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS conversation_cards ("
                                  " id INTEGER PRIMARY KEY,"
                                  " conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,"
                                  " up_to INTEGER NOT NULL,"
                                  " shown_after INTEGER NOT NULL,"
                                  " text TEXT NOT NULL,"
                                  " created_at TEXT NOT NULL)")) &&
        query.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS conversation_cards_of"
                                  " ON conversation_cards(conversation_id)")) &&
        (db.record(QStringLiteral("messages")).contains(QStringLiteral("thinking")) ||
         query.exec(QStringLiteral("ALTER TABLE messages ADD COLUMN thinking TEXT NOT NULL DEFAULT ''")));
    if (!ok)
        *why = query.lastError().text();
    return ok;
}

bool ConversationStore::setThinking(qint64 message, const QString& thinking) {
    if (!isOpen())
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE messages SET thinking = ? WHERE id = ?"));
    query.addBindValue(text(thinking));
    query.addBindValue(message);
    const bool ok = query.exec();
    return wrote(ok, query.lastError().text());
}

bool ConversationStore::addCard(qint64 conversation, const ConversationCard& card) {
    if (!isOpen() || conversation <= 0)
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("INSERT INTO conversation_cards(conversation_id, up_to, shown_after, text, created_at)"
                                 " VALUES (?, ?, ?, ?, ?)"));
    query.addBindValue(conversation);
    query.addBindValue(card.upTo);
    query.addBindValue(card.shownAfter);
    query.addBindValue(text(card.text));
    query.addBindValue((card.createdAt.isValid() ? card.createdAt : QDateTime::currentDateTimeUtc())
                           .toUTC().toString(Qt::ISODateWithMs));
    const bool ok = query.exec();
    return wrote(ok, query.lastError().text());
}

QList<ConversationCard> ConversationStore::cards(qint64 conversation) const {
    QList<ConversationCard> all;
    if (!isOpen() || conversation <= 0)
        return all;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT text, up_to, shown_after, created_at FROM conversation_cards"
                                 " WHERE conversation_id = ? ORDER BY id"));
    query.addBindValue(conversation);
    query.exec();
    while (query.next())
        all.append({query.value(0).toString(), query.value(1).toLongLong(), query.value(2).toLongLong(),
                    QDateTime::fromString(query.value(3).toString(), Qt::ISODateWithMs)});
    return all;
}

}
