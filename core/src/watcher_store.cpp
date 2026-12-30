#include "watcher_store.hpp"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QUuid>
#include <QVariant>

namespace hexcore::detail {

namespace {

constexpr int kSchema = 1;
const char* const kCreate =
    "CREATE TABLE watchers (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, purpose TEXT NOT NULL,"
    " command TEXT NOT NULL, folder TEXT NOT NULL, conversation INTEGER NOT NULL, mode TEXT NOT NULL,"
    " minutes INTEGER NOT NULL, expires TEXT NOT NULL, state TEXT NOT NULL, reason TEXT NOT NULL,"
    " pid INTEGER NOT NULL, pid_started INTEGER NOT NULL, log TEXT NOT NULL, exit_code INTEGER NOT NULL,"
    " created TEXT NOT NULL, started TEXT NOT NULL, ended TEXT NOT NULL, told INTEGER NOT NULL)";
const QLatin1String kColumns("name, purpose, command, folder, conversation, mode, minutes, expires, state, reason, pid,"
                             " pid_started, log, exit_code, created, started, ended, told, mark, end_state,"
                             " end_reason, end_forget, wake, last_event, last_event_at");
constexpr int kColumnCount = 25;
// Las que llegaron después: se añaden al abrir, sin subir la versión.
const char* const kLater[][2] = {{"mark", "TEXT NOT NULL DEFAULT ''"},
                                 {"end_state", "TEXT NOT NULL DEFAULT ''"},
                                 {"end_reason", "TEXT NOT NULL DEFAULT ''"},
                                 {"end_forget", "INTEGER NOT NULL DEFAULT 0"},
                                 {"wake", "TEXT NOT NULL DEFAULT ''"},
                                 {"last_event", "TEXT NOT NULL DEFAULT ''"},
                                 {"last_event_at", "TEXT NOT NULL DEFAULT ''"}};

QString places() {
    return QStringList(kColumnCount, QStringLiteral("?")).join(QStringLiteral(", "));
}

// Una cadena nula iría como NULL, y las columnas no lo admiten.
QString text(const QString& value) {
    return value.isNull() ? QStringLiteral("") : value;
}
QString text(const QDateTime& when) {
    return when.isValid() ? when.toUTC().toString(Qt::ISODateWithMs) : QStringLiteral("");
}
QDateTime when(const QVariant& value) {
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs).toLocalTime();
}

// En el orden de `kColumns`.
void bind(QSqlQuery& q, const Watcher& w) {
    for (const QString& value : {w.name, w.purpose, w.command, w.folder})
        q.addBindValue(text(value));
    q.addBindValue(w.conversation);
    q.addBindValue(text(w.mode));
    q.addBindValue(w.minutes);
    q.addBindValue(text(w.expires));
    q.addBindValue(text(w.state));
    q.addBindValue(text(w.reason));
    q.addBindValue(w.pid);
    q.addBindValue(w.pidStarted);
    q.addBindValue(text(w.log));
    q.addBindValue(w.exitCode);
    for (const QDateTime& value : {w.created, w.started, w.ended})
        q.addBindValue(text(value));
    q.addBindValue(w.told);
    for (const QString& value : {w.mark, w.endState, w.endReason})
        q.addBindValue(text(value));
    q.addBindValue(w.endForget);
    q.addBindValue(text(w.wake));
    q.addBindValue(text(w.lastEvent));
    q.addBindValue(text(w.lastEventAt));
}

}

WatcherStore::WatcherStore()
    : m_connection(QStringLiteral("watchers-") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

WatcherStore::~WatcherStore() {
    if (QSqlDatabase::contains(m_connection)) {
        QSqlDatabase::database(m_connection, false).close();
        QSqlDatabase::removeDatabase(m_connection);
    }
}

bool WatcherStore::open(const QString& file, QString* error) {
    QSqlDatabase db = QSqlDatabase::contains(m_connection)
                          ? QSqlDatabase::database(m_connection, false)
                          : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    const auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        db.close();
        return false;
    };
    db.close();
    db.setDatabaseName(file);
    if (!db.open())
        return fail(db.lastError().text());
    QSqlQuery query(db);
    query.exec(QStringLiteral("PRAGMA journal_mode = WAL"));
    query.exec(QStringLiteral("PRAGMA synchronous = NORMAL"));
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
        return fail(query.lastError().text());
    const int version = query.value(0).toInt();
    query.finish();
    if (version > kSchema)
        return fail(QStringLiteral("watchers.db es de una versión más nueva de Hex-core"));
    if (version == 0 && (!db.transaction() || !query.exec(QString::fromLatin1(kCreate)) ||
                         !query.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchema)) || !db.commit())) {
        const QString why = query.lastError().text();
        db.rollback();
        return fail(why);
    }
    QStringList there;
    for (query.exec(QStringLiteral("PRAGMA table_info(watchers)")); query.next();)
        there.append(query.value(1).toString());
    query.finish();
    for (const auto& column : kLater)
        if (!there.contains(QLatin1String(column[0])) &&
            !query.exec(QStringLiteral("ALTER TABLE watchers ADD COLUMN %1 %2")
                            .arg(QLatin1String(column[0]), QLatin1String(column[1]))))
            return fail(query.lastError().text());
    return true;
}

QList<Watcher> WatcherStore::all() const {
    QList<Watcher> out;
    QSqlQuery q(QSqlDatabase::database(m_connection, false));
    q.exec(QStringLiteral("SELECT id, %1 FROM watchers ORDER BY id").arg(kColumns));
    while (q.next()) {
        Watcher w;
        int i = 0;
        w.id = q.value(i++).toLongLong();
        w.name = q.value(i++).toString();
        w.purpose = q.value(i++).toString();
        w.command = q.value(i++).toString();
        w.folder = q.value(i++).toString();
        w.conversation = q.value(i++).toLongLong();
        w.mode = q.value(i++).toString();
        w.minutes = q.value(i++).toInt();
        w.expires = when(q.value(i++));
        w.state = q.value(i++).toString();
        w.reason = q.value(i++).toString();
        w.pid = q.value(i++).toLongLong();
        w.pidStarted = q.value(i++).toLongLong();
        w.log = q.value(i++).toString();
        w.exitCode = q.value(i++).toInt();
        w.created = when(q.value(i++));
        w.started = when(q.value(i++));
        w.ended = when(q.value(i++));
        w.told = q.value(i++).toBool();
        w.mark = q.value(i++).toString();
        w.endState = q.value(i++).toString();
        w.endReason = q.value(i++).toString();
        w.endForget = q.value(i++).toBool();
        w.wake = q.value(i++).toString();
        w.lastEvent = q.value(i++).toString();
        w.lastEventAt = when(q.value(i++));
        out.append(w);
    }
    return out;
}

qint64 WatcherStore::add(const Watcher& watcher) {
    QSqlQuery q(QSqlDatabase::database(m_connection, false));
    q.prepare(QStringLiteral("INSERT INTO watchers (%1) VALUES (%2)").arg(kColumns, places()));
    bind(q, watcher);
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

bool WatcherStore::update(const Watcher& watcher) {
    QSqlQuery q(QSqlDatabase::database(m_connection, false));
    q.prepare(QStringLiteral("UPDATE watchers SET (%1) = (%2) WHERE id = ?").arg(kColumns, places()));
    bind(q, watcher);
    q.addBindValue(watcher.id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool WatcherStore::remove(qint64 id) {
    QSqlQuery q(QSqlDatabase::database(m_connection, false));
    q.prepare(QStringLiteral("DELETE FROM watchers WHERE id = ?"));
    q.addBindValue(id);
    return q.exec();
}

}
