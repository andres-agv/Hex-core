#include "hexcore/conversation_store.hpp"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace hexcore {

namespace {

// Versión del esquema, en `PRAGMA user_version`. Al cambiar las tablas se sube
// y se escribe aquí el paso de la anterior a la nueva.
const int kSchema = 1;

const char* kCreate[] = {
    "CREATE TABLE conversations ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " title TEXT NOT NULL,"
    " model TEXT NOT NULL,"
    " created_at TEXT NOT NULL,"
    " updated_at TEXT NOT NULL)",
    "CREATE TABLE messages ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,"
    " role TEXT NOT NULL,"
    " text TEXT NOT NULL,"
    " note TEXT NOT NULL DEFAULT '',"
    " in_context INTEGER NOT NULL DEFAULT 1,"
    " created_at TEXT NOT NULL)",
    "CREATE INDEX messages_by_conversation ON messages(conversation_id, id)",
};

QString now() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

// Una QString nula se guardaría como NULL, y las columnas no lo admiten.
QString text(const QString& value) {
    return value.isNull() ? QStringLiteral("") : value;
}

QDateTime parse(const QVariant& value) {
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

}

ConversationStore::ConversationStore()
    : m_connection(QStringLiteral("hexcore-") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

ConversationStore::~ConversationStore() {
    if (QSqlDatabase::contains(m_connection)) {
        QSqlDatabase::database(m_connection, false).close();
        QSqlDatabase::removeDatabase(m_connection);
    }
}

bool ConversationStore::open(const QString& path, QString* error) {
    const auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        QSqlDatabase::database(m_connection, false).close();
        return false;
    };
    QSqlDatabase db = QSqlDatabase::contains(m_connection)
                          ? QSqlDatabase::database(m_connection, false)
                          : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    db.close();
    db.setDatabaseName(path);
    if (!db.open())
        return fail(db.lastError().text());

    QSqlQuery query(db);
    // Sin esto SQLite no borra los mensajes al borrar su conversación.
    if (!query.exec(QStringLiteral("PRAGMA foreign_keys = ON")))
        return fail(query.lastError().text());
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
        return fail(query.lastError().text());
    const int version = query.value(0).toInt();
    query.finish();
    if (version > kSchema)
        return fail(QStringLiteral("el fichero de conversaciones es de una versión más nueva de Hex-core"));
    if (version == 0) {
        if (!db.transaction())
            return fail(db.lastError().text());
        for (const char* statement : kCreate) {
            if (!query.exec(QString::fromLatin1(statement))) {
                const QString why = query.lastError().text();
                db.rollback();
                return fail(why);
            }
        }
        if (!query.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchema)) || !db.commit())
            return fail(db.lastError().text());
    }
    return true;
}

bool ConversationStore::isOpen() const {
    return QSqlDatabase::contains(m_connection) && QSqlDatabase::database(m_connection, false).isOpen();
}

qint64 ConversationStore::createConversation(const QString& title, const QString& model) {
    if (!isOpen())
        return 0;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral(
        "INSERT INTO conversations(title, model, created_at, updated_at) VALUES (?, ?, ?, ?)"));
    const QString stamp = now();
    query.addBindValue(text(title));
    query.addBindValue(text(model));
    query.addBindValue(stamp);
    query.addBindValue(stamp);
    return query.exec() ? query.lastInsertId().toLongLong() : 0;
}

QList<ConversationSummary> ConversationStore::conversations() const {
    QList<ConversationSummary> list;
    if (!isOpen())
        return list;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.exec(QStringLiteral("SELECT id, title, updated_at FROM conversations ORDER BY updated_at DESC, id DESC"));
    while (query.next())
        list.append({query.value(0).toLongLong(), query.value(1).toString(), parse(query.value(2))});
    return list;
}

QList<StoredMessage> ConversationStore::messages(qint64 conversation) const {
    QList<StoredMessage> list;
    if (!isOpen())
        return list;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral(
        "SELECT id, role, text, note, in_context, created_at FROM messages WHERE conversation_id = ? ORDER BY id"));
    query.addBindValue(conversation);
    query.exec();
    while (query.next())
        list.append({query.value(0).toLongLong(), query.value(1).toString(), query.value(2).toString(),
                     query.value(3).toString(), query.value(4).toBool(), parse(query.value(5))});
    return list;
}

void ConversationStore::removeConversation(qint64 conversation) {
    if (!isOpen())
        return;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("DELETE FROM conversations WHERE id = ?"));
    query.addBindValue(conversation);
    query.exec();
}

qint64 ConversationStore::appendMessage(qint64 conversation, const QString& role, const QString& text) {
    if (!isOpen())
        return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    const QString stamp = now();
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT INTO messages(conversation_id, role, text, created_at) VALUES (?, ?, ?, ?)"));
    query.addBindValue(conversation);
    query.addBindValue(role);
    query.addBindValue(hexcore::text(text));
    query.addBindValue(stamp);
    if (!query.exec())
        return 0;   // p. ej. la conversación no existe
    const qint64 id = query.lastInsertId().toLongLong();
    // La conversación sube a lo alto de la lista.
    query.prepare(QStringLiteral("UPDATE conversations SET updated_at = ? WHERE id = ?"));
    query.addBindValue(stamp);
    query.addBindValue(conversation);
    query.exec();
    return id;
}

void ConversationStore::updateMessage(qint64 message, const QString& text, const QString& note, bool inContext) {
    if (!isOpen())
        return;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE messages SET text = ?, note = ?, in_context = ? WHERE id = ?"));
    query.addBindValue(hexcore::text(text));
    query.addBindValue(hexcore::text(note));
    query.addBindValue(inContext);
    query.addBindValue(message);
    query.exec();
}

}
