#include "hexcore/conversation_store.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <QVariant>

#include <utility>

#include "text_fold.hpp"

namespace hexcore {

using detail::fold;

namespace {

// Versión del esquema, en `PRAGMA user_version`. Al cambiar las tablas se sube
// y se escribe aquí el paso de la anterior a la nueva.
const int kSchema = 8;

const char* kCreate[] = {
    "CREATE TABLE conversations ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " title TEXT NOT NULL,"
    " model TEXT NOT NULL,"
    " created_at TEXT NOT NULL,"
    " updated_at TEXT NOT NULL,"
    " pinned INTEGER NOT NULL DEFAULT 0,"
    " mode TEXT NOT NULL DEFAULT 'chat',"
    " tools TEXT NOT NULL DEFAULT '')",
    "CREATE TABLE messages ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,"
    " role TEXT NOT NULL,"
    " text TEXT NOT NULL,"
    " note TEXT NOT NULL DEFAULT '',"
    " in_context INTEGER NOT NULL DEFAULT 1,"
    " created_at TEXT NOT NULL,"
    " tools TEXT NOT NULL DEFAULT '')",
    "CREATE INDEX messages_by_conversation ON messages(conversation_id, id)",
    "CREATE TABLE message_images ("
    " message_id INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " name TEXT NOT NULL,"
    " PRIMARY KEY (message_id, position))",
    "CREATE TABLE message_documents ("
    " message_id INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " name TEXT NOT NULL,"
    " text TEXT NOT NULL,"
    " truncated INTEGER NOT NULL DEFAULT 0,"
    " url TEXT NOT NULL DEFAULT '',"
    " whole TEXT NOT NULL DEFAULT '',"
    " PRIMARY KEY (message_id, position))",
    "CREATE TABLE desk_files ("
    " conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " path TEXT NOT NULL,"
    " PRIMARY KEY (conversation_id, position))",
};

// De la versión 1 a la 2: los mensajes pueden llevar imágenes.
const char* kFrom1 =
    "CREATE TABLE message_images ("
    " message_id INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " name TEXT NOT NULL,"
    " PRIMARY KEY (message_id, position))";

// De la versión 2 a la 3: los mensajes pueden llevar documentos.
const char* kFrom2 =
    "CREATE TABLE message_documents ("
    " message_id INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " name TEXT NOT NULL,"
    " text TEXT NOT NULL,"
    " truncated INTEGER NOT NULL DEFAULT 0,"
    " url TEXT NOT NULL DEFAULT '',"
    " PRIMARY KEY (message_id, position))";

// De la versión 3 a la 4: una respuesta guarda las herramientas que usó.
const char* kFrom3 = "ALTER TABLE messages ADD COLUMN tools TEXT NOT NULL DEFAULT ''";

// De la versión 4 a la 5: una conversación se puede anclar arriba de la lista.
const char* kFrom4 = "ALTER TABLE conversations ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0";

// De la versión 5 a la 6: una conversación es de un modo (las de antes, de
// chat) y, si es de agente, lleva las herramientas que se le eligieron.
const char* kFrom5Mode = "ALTER TABLE conversations ADD COLUMN mode TEXT NOT NULL DEFAULT 'chat'";
const char* kFrom5Tools = "ALTER TABLE conversations ADD COLUMN tools TEXT NOT NULL DEFAULT ''";

// De la versión 6 a la 7: de un documento que no cabía se guarda también el
// texto entero, para que el modelo pueda seguir leyéndolo (`read_document`).
const char* kFrom6 = "ALTER TABLE message_documents ADD COLUMN whole TEXT NOT NULL DEFAULT ''";

// De la versión 7 a la 8: una conversación del chat tiene su mesa de trabajo,
// los ficheros con los que se trabaja en ella (desk.hpp).
const char* kFrom7 =
    "CREATE TABLE IF NOT EXISTS desk_files ("
    " conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " path TEXT NOT NULL,"
    " PRIMARY KEY (conversation_id, position))";

// Los pasos, en orden. `from` es la última versión que aún no lo tiene: se
// aplica a los ficheros de esa versión o de una anterior. Todos llevan la
// suya: uno sin ella se repetiría en un fichero que ya lo tiene, su
// `ADD COLUMN` fallaría y el historial no se abriría.
struct Step {
    int from;
    const char* statement;
};
const Step kSteps[] = {{1, kFrom1}, {2, kFrom2}, {3, kFrom3}, {4, kFrom4}, {5, kFrom5Mode}, {5, kFrom5Tools}, {6, kFrom6}, {7, kFrom7}};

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

// Una fila de «SELECT id, title, updated_at, pinned, mode, tools».
ConversationSummary summaryAt(const QSqlQuery& query) {
    ConversationSummary summary{query.value(0).toLongLong(), query.value(1).toString(), parse(query.value(2))};
    summary.pinned = query.value(3).toBool();
    summary.mode = query.value(4).toString();
    summary.tools = query.value(5).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    return summary;
}

// Unas palabras de `text` alrededor de la posición `at`, en una línea.
QString excerpt(const QString& text, qsizetype at) {
    const qsizetype before = 30, length = 100;
    qsizetype start = qMax<qsizetype>(0, at - before);
    if (start > 0) {
        const qsizetype space = text.lastIndexOf(QLatin1Char(' '), start);
        start = space >= 0 && at - space <= before + 15 ? space + 1 : start;
    }
    QString piece = text.mid(start, length);
    const bool cut = start + length < text.size();
    if (cut) {
        const qsizetype space = piece.lastIndexOf(QLatin1Char(' '));
        if (space > length / 2)
            piece.truncate(space);
    }
    piece = piece.simplified();
    if (start > 0)
        piece.prepend(QChar(0x2026));
    if (cut)
        piece.append(QChar(0x2026));
    return piece;
}

}

ConversationStore::ConversationStore()
    : m_connection(QStringLiteral("hexcore-") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

QString ConversationStore::importImage(const QString& sourcePath, QString* error) {
    const auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        return QString();
    };
    if (!isOpen())
        return fail(QStringLiteral("el almacén no está abierto"));
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly))
        return fail(source.errorString());
    const QByteArray bytes = source.readAll();
    const QString suffix = QFileInfo(sourcePath).suffix().toLower();
    const QString name = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().left(32)) +
                         QLatin1Char('.') + (suffix.isEmpty() ? QStringLiteral("img") : suffix);
    const QDir folder(m_files);
    if (!folder.mkpath(QStringLiteral(".")))
        return fail(QStringLiteral("no se pudo crear ") + QDir::toNativeSeparators(m_files));
    if (!folder.exists(name)) {
        QSaveFile target(folder.filePath(name));
        if (!target.open(QIODevice::WriteOnly) || target.write(bytes) != bytes.size() || !target.commit())
            return fail(target.errorString());
    }
    return name;
}

QString ConversationStore::imagePath(const QString& name) const {
    return name.isEmpty() ? QString() : QDir(m_files).filePath(name);
}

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
    // Guardar un mensaje no espera al disco cada vez (se escribe en el hilo de
    // la interfaz): con WAL se sincroniza al pasar el diario al fichero. Si no
    // se puede (una unidad de red), sigue como estaba.
    query.exec(QStringLiteral("PRAGMA journal_mode = WAL"));
    query.exec(QStringLiteral("PRAGMA synchronous = NORMAL"));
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
    } else if (version < kSchema) {
        // Antes de tocarlo, una copia del fichero como estaba, junto a él. Si
        // ya hay una de esa versión (un intento anterior), vale esa.
        // Con WAL lo último puede estar aún en el diario: primero al fichero.
        if (path != QLatin1String(":memory:")) {
            query.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
            QFile::copy(path, path + QStringLiteral(".v%1.bak").arg(version));
        }
        if (!db.transaction())
            return fail(db.lastError().text());
        // Cada paso que falte, en orden.
        for (const Step& step : kSteps) {
            if (version <= step.from && !query.exec(QString::fromLatin1(step.statement))) {
                const QString why = query.lastError().text();
                db.rollback();
                return fail(why);
            }
        }
        if (!query.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchema)) || !db.commit())
            return fail(db.lastError().text());
    }
    // Si Hex murió a media respuesta quedó su fila vacía, y al reabrir se le
    // mandaba al modelo una respuesta en blanco. Ni ella ni su pregunta
    // vuelven a él; en pantalla siguen. (Al abrir no hay turno en marcha: una
    // respuesta sin texto, sin nota y sin herramientas solo puede ser eso.)
    const char* const orphan = "role = 'assistant' AND text = '' AND note = '' AND tools = '' AND in_context = 1";
    query.exec(QStringLiteral(
        "UPDATE messages SET in_context = 0 WHERE role = 'user' AND id IN ("
        "SELECT (SELECT MAX(u.id) FROM messages u WHERE u.conversation_id = a.conversation_id AND u.id < a.id)"
        " FROM messages a WHERE a.%1)").arg(QLatin1String(orphan)));
    query.exec(QStringLiteral("UPDATE messages SET in_context = 0 WHERE %1").arg(QLatin1String(orphan)));
    prepareIndex();
    if (QString why; !prepareCards(&why))
        return fail(why);
    if (path == QLatin1String(":memory:")) {
        m_temporary = std::make_unique<QTemporaryDir>();
        m_files = m_temporary->path();
    } else {
        m_temporary.reset();
        m_files = QFileInfo(path).absoluteDir().filePath(QStringLiteral("attachments"));
    }
    return true;
}

bool ConversationStore::isOpen() const {
    return QSqlDatabase::contains(m_connection) && QSqlDatabase::database(m_connection, false).isOpen();
}

qint64 ConversationStore::createConversation(const QString& title, const QString& model, const QString& mode,
                                             const QStringList& tools) {
    if (!isOpen())
        return 0;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral(
        "INSERT INTO conversations(title, model, created_at, updated_at, mode, tools) VALUES (?, ?, ?, ?, ?, ?)"));
    const QString stamp = now();
    query.addBindValue(text(title));
    query.addBindValue(text(model));
    query.addBindValue(stamp);
    query.addBindValue(stamp);
    query.addBindValue(mode.isEmpty() ? QStringLiteral("chat") : mode);
    query.addBindValue(text(tools.join(QLatin1Char(','))));
    return query.exec() ? query.lastInsertId().toLongLong() : 0;
}

QList<ConversationSummary> ConversationStore::conversations(const QString& mode) const {
    QList<ConversationSummary> list;
    if (!isOpen())
        return list;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    // Las ancladas primero; dentro de cada grupo, la última usada arriba.
    query.prepare(QStringLiteral("SELECT id, title, updated_at, pinned, mode, tools FROM conversations "
                                 "WHERE ? = '' OR mode = ? ORDER BY pinned DESC, updated_at DESC, id DESC"));
    query.addBindValue(text(mode));
    query.addBindValue(text(mode));
    query.exec();
    while (query.next())
        list.append(summaryAt(query));
    return list;
}

ConversationSummary ConversationStore::conversation(qint64 id) const {
    if (!isOpen())
        return {};
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT id, title, updated_at, pinned, mode, tools FROM conversations WHERE id = ?"));
    query.addBindValue(id);
    return query.exec() && query.next() ? summaryAt(query) : ConversationSummary{};
}

bool ConversationStore::setConversationTools(qint64 conversation, const QStringList& tools) {
    if (!isOpen())
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE conversations SET tools = ? WHERE id = ?"));
    query.addBindValue(text(tools.join(QLatin1Char(','))));
    query.addBindValue(conversation);
    return query.exec() && query.numRowsAffected() > 0;
}

QList<ConversationSummary> ConversationStore::search(const QString& filter, const QString& mode) const {
    static const QRegularExpression spaces(QStringLiteral("\\s+"));
    const QStringList words = fold(filter).split(spaces, Qt::SkipEmptyParts);
    QList<ConversationSummary> all = conversations(mode);
    if (words.isEmpty() || all.isEmpty())
        return all;
    // De cada una, las palabras que aún no han salido y si hace falta su trozo.
    QHash<qint64, qsizetype> rows;
    QList<QStringList> missing(all.size());
    QList<bool> wantsSnippet(all.size());
    for (qsizetype row = 0; row < all.size(); ++row) {
        rows.insert(all.at(row).id, row);
        const QString title = fold(all.at(row).title);
        for (const QString& word : words)
            if (!title.contains(word))
                missing[row].append(word);
        wantsSnippet[row] = !title.contains(words.first());
    }
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.setForwardOnly(true);
    query.exec(QStringLiteral("SELECT conversation_id, text FROM messages WHERE text <> '' ORDER BY conversation_id, id"));
    while (query.next()) {
        const qsizetype row = rows.value(query.value(0).toLongLong(), -1);
        if (row < 0 || (missing.at(row).isEmpty() && !wantsSnippet.at(row)))
            continue;
        const QString text = query.value(1).toString();
        QList<qsizetype> origin;
        const QString folded = fold(text, &origin);
        missing[row].removeIf([&](const QString& word) { return folded.contains(word); });
        if (wantsSnippet.at(row)) {
            const qsizetype at = folded.indexOf(words.first());
            if (at >= 0) {
                all[row].snippet = excerpt(text, origin.at(at));
                wantsSnippet[row] = false;
            }
        }
    }
    QList<ConversationSummary> found;
    for (qsizetype row = 0; row < all.size(); ++row)
        if (missing.at(row).isEmpty())
            found.append(all.at(row));
    return found;
}

bool ConversationStore::renameConversation(qint64 conversation, const QString& title) {
    const QString clean = title.simplified();
    if (!isOpen() || clean.isEmpty())
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE conversations SET title = ? WHERE id = ?"));
    query.addBindValue(clean);
    query.addBindValue(conversation);
    return query.exec() && query.numRowsAffected() > 0;
}

bool ConversationStore::pinConversation(qint64 conversation, bool pinned) {
    if (!isOpen())
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE conversations SET pinned = ? WHERE id = ?"));
    query.addBindValue(pinned ? 1 : 0);
    query.addBindValue(conversation);
    return query.exec() && query.numRowsAffected() > 0;
}

QList<StoredMessage> ConversationStore::messages(qint64 conversation) const {
    QList<StoredMessage> list;
    if (!isOpen())
        return list;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral(
        "SELECT id, role, text, note, in_context, created_at, tools, thinking FROM messages WHERE conversation_id = ?"
        " ORDER BY id"));
    query.addBindValue(conversation);
    query.exec();
    while (query.next())
        list.append({query.value(0).toLongLong(), query.value(1).toString(), query.value(2).toString(),
                     query.value(3).toString(), query.value(4).toBool(), parse(query.value(5)), {}, {},
                     query.value(6).toString(), query.value(7).toString()});
    query.prepare(QStringLiteral(
        "SELECT i.message_id, i.name FROM message_images i JOIN messages m ON m.id = i.message_id"
        " WHERE m.conversation_id = ? ORDER BY i.message_id, i.position"));
    query.addBindValue(conversation);
    query.exec();
    // Las dos consultas van en el mismo orden de mensaje: se recorren a la par.
    qsizetype at = 0;
    while (query.next()) {
        const qint64 message = query.value(0).toLongLong();
        while (at < list.size() && list.at(at).id != message)
            ++at;
        if (at < list.size())
            list[at].images.append(query.value(1).toString());
    }
    query.prepare(QStringLiteral(
        "SELECT d.message_id, d.name, d.text, d.truncated, d.url FROM message_documents d"
        " JOIN messages m ON m.id = d.message_id"
        " WHERE m.conversation_id = ? ORDER BY d.message_id, d.position"));
    query.addBindValue(conversation);
    query.exec();
    at = 0;
    while (query.next()) {
        const qint64 message = query.value(0).toLongLong();
        while (at < list.size() && list.at(at).id != message)
            ++at;
        if (at < list.size())
            list[at].documents.append({query.value(1).toString(), query.value(2).toString(),
                                       query.value(3).toBool(), query.value(4).toString()});
    }
    return list;
}

QList<StoredDocument> ConversationStore::attachedDocuments(qint64 conversation) const {
    QList<StoredDocument> list;
    if (!isOpen())
        return list;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral(
        "SELECT d.name, d.text, d.truncated, d.whole FROM message_documents d"
        " JOIN messages m ON m.id = d.message_id"
        " WHERE m.conversation_id = ? AND d.url = '' ORDER BY d.message_id, d.position"));
    query.addBindValue(conversation);
    query.exec();
    while (query.next())
        list.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toBool(), {},
                     query.value(3).toString()});
    return list;
}

void ConversationStore::removeConversation(qint64 conversation) {
    if (!isOpen())
        return;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    QStringList images;
    query.prepare(QStringLiteral(
        "SELECT DISTINCT i.name FROM message_images i JOIN messages m ON m.id = i.message_id"
        " WHERE m.conversation_id = ?"));
    query.addBindValue(conversation);
    query.exec();
    while (query.next())
        images.append(query.value(0).toString());
    // Y las que creó el modelo, que van con las herramientas de la respuesta.
    query.prepare(QStringLiteral("SELECT tools FROM messages WHERE conversation_id = ? AND tools IS NOT NULL"));
    query.addBindValue(conversation);
    query.exec();
    while (query.next())
        for (const QJsonValue& round : QJsonDocument::fromJson(query.value(0).toString().toUtf8()).array())
            for (const QJsonValue& call : round.toArray()) {
                const QJsonObject image = call[QLatin1String("image")].toObject();
                if (image[QLatin1String("stored")].toBool() && !image[QLatin1String("file")].toString().isEmpty())
                    images.append(image[QLatin1String("file")].toString());
            }
    query.prepare(QStringLiteral("DELETE FROM conversations WHERE id = ?"));
    query.addBindValue(conversation);
    query.exec();
    // Una imagen se borra del disco cuando ya no la usa ningún mensaje.
    for (const QString& image : std::as_const(images)) {
        query.prepare(QStringLiteral("SELECT 1 FROM message_images WHERE name = ? LIMIT 1"));
        query.addBindValue(image);
        if (query.exec() && !query.next())
            QFile::remove(imagePath(image));
    }
}

bool ConversationStore::wrote(bool ok, const QString& why) {
    if (!ok && m_writeError.isEmpty())
        m_writeError = why.isEmpty() ? QStringLiteral("no se pudo escribir en el fichero de conversaciones") : why;
    return ok;
}

QString ConversationStore::takeWriteError() {
    return std::exchange(m_writeError, {});
}

qint64 ConversationStore::appendMessage(qint64 conversation, const QString& role, const QString& text,
                                        const QStringList& images, const QList<StoredDocument>& documents,
                                        const QString& note, bool inContext) {
    if (!isOpen())
        return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    // Todo o nada: un mensaje con la mitad de sus adjuntos sería otro mensaje.
    if (!db.transaction())
        return wrote(false, db.lastError().text()), 0;
    const auto fail = [&](const QString& why) {
        db.rollback();
        wrote(false, why);
        return 0;
    };
    const QString stamp = now();
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT INTO messages(conversation_id, role, text, note, in_context, created_at) VALUES (?, ?, ?, ?, ?, ?)"));
    query.addBindValue(conversation);
    query.addBindValue(role);
    query.addBindValue(hexcore::text(text));
    query.addBindValue(hexcore::text(note));
    query.addBindValue(inContext);
    query.addBindValue(stamp);
    if (!query.exec())
        return fail(query.lastError().text());   // p. ej. la conversación no existe
    const qint64 id = query.lastInsertId().toLongLong();
    for (qsizetype i = 0; i < images.size(); ++i) {
        query.prepare(QStringLiteral("INSERT INTO message_images(message_id, position, name) VALUES (?, ?, ?)"));
        query.addBindValue(id);
        query.addBindValue(i);
        query.addBindValue(images.at(i));
        if (!query.exec())
            return fail(query.lastError().text());
    }
    QString why;
    if (!insertDocuments(id, documents, &why))
        return fail(why);
    // La conversación sube a lo alto de la lista.
    query.prepare(QStringLiteral("UPDATE conversations SET updated_at = ? WHERE id = ?"));
    query.addBindValue(stamp);
    query.addBindValue(conversation);
    if (!query.exec())
        return fail(query.lastError().text());
    query.finish();
    if (!db.commit())
        return fail(db.lastError().text());
    return id;
}

bool ConversationStore::insertDocuments(qint64 message, const QList<StoredDocument>& documents, QString* why) {
    if (documents.isEmpty())
        return true;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT COALESCE(MAX(position) + 1, 0) FROM message_documents WHERE message_id = ?"));
    query.addBindValue(message);
    const int first = query.exec() && query.next() ? query.value(0).toInt() : 0;
    for (qsizetype i = 0; i < documents.size(); ++i) {
        query.prepare(QStringLiteral(
            "INSERT INTO message_documents(message_id, position, name, text, truncated, url, whole)"
            " VALUES (?, ?, ?, ?, ?, ?, ?)"));
        query.addBindValue(message);
        query.addBindValue(first + i);
        query.addBindValue(hexcore::text(documents.at(i).name));
        query.addBindValue(hexcore::text(documents.at(i).text));
        query.addBindValue(documents.at(i).truncated);
        query.addBindValue(hexcore::text(documents.at(i).url));
        query.addBindValue(hexcore::text(documents.at(i).whole));
        if (!query.exec()) {
            *why = query.lastError().text();
            return false;
        }
    }
    return true;
}

bool ConversationStore::addDocuments(qint64 message, const QList<StoredDocument>& documents) {
    if (!isOpen())
        return false;
    if (documents.isEmpty())
        return true;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!db.transaction())
        return wrote(false, db.lastError().text());
    QString why;
    if (!insertDocuments(message, documents, &why)) {
        db.rollback();
        return wrote(false, why);
    }
    const bool ok = db.commit();
    return wrote(ok, db.lastError().text());
}

bool ConversationStore::updateMessage(qint64 message, const QString& text, const QString& note, bool inContext) {
    if (!isOpen())
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE messages SET text = ?, note = ?, in_context = ? WHERE id = ?"));
    query.addBindValue(hexcore::text(text));
    query.addBindValue(hexcore::text(note));
    query.addBindValue(inContext);
    query.addBindValue(message);
    const bool ok = query.exec();
    return wrote(ok, query.lastError().text());
}

bool ConversationStore::setInContext(qint64 message, bool inContext) {
    if (!isOpen())
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE messages SET in_context = ? WHERE id = ?"));
    query.addBindValue(inContext);
    query.addBindValue(message);
    const bool ok = query.exec();
    return wrote(ok, query.lastError().text());
}

bool ConversationStore::setTools(qint64 message, const QString& tools) {
    if (!isOpen())
        return false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("UPDATE messages SET tools = ? WHERE id = ?"));
    query.addBindValue(hexcore::text(tools));
    query.addBindValue(message);
    const bool ok = query.exec();
    return wrote(ok, query.lastError().text());
}

}
