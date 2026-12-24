// MemoryStore: la cola de trabajos y los mensajes que `recall` no enseña.
#include "hexcore/memory/memory_store.hpp"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>

#include "memory_store_dates.hpp"

namespace hexcore::memory {

namespace {

Job::State jobStateFromName(const QString& name) {
    if (name == QLatin1String("running")) return Job::State::Running;
    if (name == QLatin1String("done")) return Job::State::Done;
    if (name == QLatin1String("failed")) return Job::State::Failed;
    return Job::State::Pending;
}

Job readJob(const QSqlQuery& q) {
    Job j;
    j.id = q.value(0).toLongLong();
    j.kind = q.value(1).toString();
    j.conversationId = q.value(2).toLongLong();
    j.messageId = q.value(3).toLongLong();
    j.state = jobStateFromName(q.value(4).toString());
    j.attempts = q.value(5).toInt();
    j.error = q.value(6).toString();
    j.createdAt = parse(q.value(7));
    return j;
}

const char* kJobColumns = "id, kind, conversation_id, message_id, state, attempts, error, created_at";

}

QString jobStateName(Job::State state) {
    switch (state) {
    case Job::State::Pending: return QStringLiteral("pending");
    case Job::State::Running: return QStringLiteral("running");
    case Job::State::Done: return QStringLiteral("done");
    case Job::State::Failed: return QStringLiteral("failed");
    }
    return {};
}

void MemoryStore::hideMessage(qint64 messageId, qint64 conversationId) {
    hideMessages({{messageId, conversationId}});
}

// De una vez: olvidar algo muy dicho son cientos, y cada escritura suelta
// espera al disco.
bool MemoryStore::hideMessages(const QList<MessagePlace>& messages) {
    if (!isOpen())
        return false;
    if (messages.isEmpty())
        return true;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    bool ok = q.prepare(
        QStringLiteral("INSERT OR IGNORE INTO hidden_messages (message_id, conversation_id) VALUES (?, ?)"));
    for (const MessagePlace& place : messages) {
        if (!ok)
            break;
        if (place.message <= 0)
            continue;
        q.addBindValue(place.message);
        q.addBindValue(place.conversation);
        ok = q.exec();
    }
    q.finish();
    if (ok && db.commit())
        return true;
    db.rollback();
    return false;
}

QSet<qint64> MemoryStore::hiddenMessages() const {
    QSet<qint64> out;
    if (!isOpen())
        return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.exec(QStringLiteral("SELECT message_id FROM hidden_messages"));
    while (q.next())
        out.insert(q.value(0).toLongLong());
    return out;
}

QDateTime MemoryStore::forgottenUntil() const {
    if (!isOpen())
        return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("SELECT value FROM marks WHERE name = 'forgotten_until'")) && q.next()
               ? parse(q.value(0))
               : QDateTime();
}

qint64 MemoryStore::enqueue(const QString& kind, qint64 conversationId, qint64 messageId) {
    if (!isOpen() || kind.isEmpty() || messageId <= 0)
        return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO jobs (kind, conversation_id, message_id, state, created_at)"
                             " VALUES (?, ?, ?, 'pending', ?)"));
    q.addBindValue(kind);
    q.addBindValue(conversationId);
    q.addBindValue(messageId);
    q.addBindValue(stamp({}));
    if (!q.exec())
        return 0;
    QSqlQuery find(QSqlDatabase::database(m_connection));
    find.prepare(QStringLiteral("SELECT id FROM jobs WHERE kind = ? AND message_id = ?"));
    find.addBindValue(kind);
    find.addBindValue(messageId);
    return find.exec() && find.next() ? find.value(0).toLongLong() : 0;
}

Job MemoryStore::nextJob() const {
    if (!isOpen())
        return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (!q.exec(QStringLiteral("SELECT %1 FROM jobs WHERE state = 'pending' ORDER BY id LIMIT 1")
                    .arg(QLatin1String(kJobColumns))) ||
        !q.next())
        return {};
    return readJob(q);
}

Job MemoryStore::job(qint64 id) const {
    if (!isOpen())
        return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT %1 FROM jobs WHERE id = ?").arg(QLatin1String(kJobColumns)));
    q.addBindValue(id);
    return q.exec() && q.next() ? readJob(q) : Job{};
}

void MemoryStore::startJob(qint64 id) {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE jobs SET state = 'running' WHERE id = ? AND state = 'pending'"));
    q.addBindValue(id);
    q.exec();
}

void MemoryStore::finishJob(qint64 id) {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE jobs SET state = 'done', error = '' WHERE id = ?"));
    q.addBindValue(id);
    q.exec();
}

void MemoryStore::failJob(qint64 id, const QString& error, int maxAttempts) {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral(
        "UPDATE jobs SET attempts = attempts + 1, error = ?,"
        " state = CASE WHEN attempts + 1 >= ? THEN 'failed' ELSE 'pending' END WHERE id = ?"));
    q.addBindValue(error);
    q.addBindValue(maxAttempts);
    q.addBindValue(id);
    q.exec();
}

void MemoryStore::yieldJob(qint64 id) {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE jobs SET state = 'pending' WHERE id = ? AND state = 'running'"));
    q.addBindValue(id);
    q.exec();
}

}
