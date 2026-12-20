// ConversationStore: la mesa de trabajo de cada conversación (desk.hpp). Solo
// las rutas, en orden; los ficheros siguen donde la persona los tiene.
#include "hexcore/conversation_store.hpp"

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QVariant>

namespace hexcore {

QStringList ConversationStore::deskFiles(qint64 conversation) const {
    QStringList paths;
    if (!isOpen() || conversation <= 0)
        return paths;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT path FROM desk_files WHERE conversation_id = ? ORDER BY position"));
    query.addBindValue(conversation);
    query.exec();
    while (query.next())
        paths.append(query.value(0).toString());
    return paths;
}

bool ConversationStore::setDeskFiles(qint64 conversation, const QStringList& paths) {
    if (!isOpen() || conversation <= 0)
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!db.transaction())
        return wrote(false, db.lastError().text());
    QSqlQuery query(db);
    query.prepare(QStringLiteral("DELETE FROM desk_files WHERE conversation_id = ?"));
    query.addBindValue(conversation);
    bool ok = query.exec();
    for (qsizetype i = 0; ok && i < paths.size(); ++i) {
        query.prepare(QStringLiteral("INSERT INTO desk_files(conversation_id, position, path) VALUES (?, ?, ?)"));
        query.addBindValue(conversation);
        query.addBindValue(qint64(i));
        query.addBindValue(paths.at(i));
        ok = query.exec();
    }
    if (!ok) {
        const QString why = query.lastError().text();
        db.rollback();
        return wrote(false, why);
    }
    return wrote(db.commit(), db.lastError().text());
}

QString ConversationStore::deskHistoryFolder() const {
    if (m_files.isEmpty())
        return {};
    // `m_files` es la carpeta de las imágenes: con `:memory:`, la temporal
    // entera; si no, la de al lado del fichero de conversaciones.
    if (m_temporary)
        return QDir(m_files).filePath(QStringLiteral("desk-history"));
    return QFileInfo(m_files).absoluteDir().filePath(QStringLiteral("desk-history"));
}

}
