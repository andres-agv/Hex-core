#include "hexcore/memory/memory_store.hpp"

#include "hexcore/memory/note_rules.hpp"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>
#include <QVariant>

#include <utility>

namespace hexcore::memory {

namespace {

// Versión del esquema de `memory.db`, en `PRAGMA user_version`. Independiente
// de la de `conversations.db`. Al cambiar las tablas se sube y se escribe aquí
// el paso de la anterior a la nueva.
const int kSchema = 1;

const char* kCreate[] = {
    "CREATE TABLE facts ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " subject TEXT NOT NULL,"
    " attribute TEXT NOT NULL,"
    " value TEXT NOT NULL,"
    " sentence TEXT NOT NULL,"
    " state TEXT NOT NULL,"
    " origin TEXT NOT NULL,"
    " quote TEXT NOT NULL,"
    " conversation_id INTEGER,"
    " message_id INTEGER,"
    " replaces INTEGER,"
    " created_at TEXT NOT NULL,"
    " confirmed_at TEXT,"
    " superseded_at TEXT,"
    " last_used_at TEXT,"
    " uses INTEGER NOT NULL DEFAULT 0,"
    " pinned INTEGER NOT NULL DEFAULT 0,"
    " section TEXT NOT NULL DEFAULT '',"
    " important INTEGER NOT NULL DEFAULT 0)",
    "CREATE INDEX facts_by_key ON facts(subject, attribute, state)",
    "CREATE TABLE jobs ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " kind TEXT NOT NULL,"
    " conversation_id INTEGER NOT NULL,"
    " message_id INTEGER NOT NULL,"
    " state TEXT NOT NULL,"
    " attempts INTEGER NOT NULL DEFAULT 0,"
    " error TEXT NOT NULL DEFAULT '',"
    " created_at TEXT NOT NULL,"
    " UNIQUE (kind, message_id))",
};

const char* kFactColumns =
    "id, subject, attribute, value, sentence, state, origin, quote, conversation_id, message_id, replaces,"
    " created_at, confirmed_at, superseded_at, last_used_at, uses, pinned, section, important";

QString stamp(const QDateTime& when) {
    return (when.isValid() ? when : QDateTime::currentDateTimeUtc()).toUTC().toString(Qt::ISODateWithMs);
}

QDateTime parse(const QVariant& value) {
    return value.isNull() ? QDateTime() : QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

// 0 se guarda como NULL: «sin conversación».
QVariant idOrNull(qint64 id) {
    return id > 0 ? QVariant(id) : QVariant(QMetaType(QMetaType::LongLong));
}

Fact readFact(const QSqlQuery& q) {
    Fact f;
    f.id = q.value(0).toLongLong();
    f.subject = q.value(1).toString();
    f.attribute = q.value(2).toString();
    f.value = q.value(3).toString();
    f.sentence = q.value(4).toString();
    f.state = stateFromName(q.value(5).toString());
    f.origin = originFromName(q.value(6).toString());
    f.quote = q.value(7).toString();
    f.conversationId = q.value(8).toLongLong();
    f.messageId = q.value(9).toLongLong();
    f.replaces = q.value(10).toLongLong();
    f.createdAt = parse(q.value(11));
    f.confirmedAt = parse(q.value(12));
    f.supersededAt = parse(q.value(13));
    f.lastUsedAt = parse(q.value(14));
    f.uses = q.value(15).toInt();
    f.pinned = q.value(16).toBool();
    f.section = sectionFromName(q.value(17).toString());
    f.important = q.value(18).toBool();
    return f;
}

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

MemoryStore::MemoryStore()
    : m_connection(QStringLiteral("hexmemory-") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

MemoryStore::~MemoryStore() {
    close();
}

void MemoryStore::close() {
    if (QSqlDatabase::contains(m_connection)) {
        QSqlDatabase::database(m_connection, false).close();
        QSqlDatabase::removeDatabase(m_connection);
    }
}

bool MemoryStore::isOpen() const {
    return QSqlDatabase::contains(m_connection) && QSqlDatabase::database(m_connection, false).isOpen();
}

bool MemoryStore::open(const QString& path, QString* error) {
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
    // Como conversations.db: sin esperar al disco en cada escritura.
    query.exec(QStringLiteral("PRAGMA journal_mode = WAL"));
    query.exec(QStringLiteral("PRAGMA synchronous = NORMAL"));
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
        return fail(query.lastError().text());
    const int version = query.value(0).toInt();
    query.finish();
    if (version > kSchema)
        return fail(QStringLiteral("el fichero de memoria es de una versión más nueva de Hex-core"));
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
    // Llegaron después (2026-12-22). Se añaden sin subir la versión: un Hex
    // anterior no las mira y sigue abriendo el fichero.
    const QSqlRecord had = db.record(QStringLiteral("facts"));
    const std::pair<QString, QString> later[] = {
        {QStringLiteral("pinned"), QStringLiteral("INTEGER NOT NULL DEFAULT 0")},
        {QStringLiteral("section"), QStringLiteral("TEXT NOT NULL DEFAULT ''")},
        {QStringLiteral("important"), QStringLiteral("INTEGER NOT NULL DEFAULT 0")},
    };
    for (const auto& [name, type] : later)
        if (!had.contains(name) && !query.exec(QStringLiteral("ALTER TABLE facts ADD COLUMN %1 %2").arg(name, type)))
            return fail(query.lastError().text());
    // Lo que ya había, a su apartado.
    if (!had.contains(QStringLiteral("section")))
        for (const Fact& fact : facts(FactState::Confirmed))
            setPlace(fact.id, guessSection(fact.sentence), false);
    // Lo que corría cuando Hex se cerró vuelve a la cola.
    query.exec(QStringLiteral("UPDATE jobs SET state = 'pending' WHERE state = 'running'"));
    return true;
}

QList<Fact> MemoryStore::query(const QString& where, const QVariantList& values) const {
    QList<Fact> out;
    if (!isOpen())
        return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT %1 FROM facts %2 ORDER BY id DESC").arg(QLatin1String(kFactColumns), where));
    for (const QVariant& value : values)
        q.addBindValue(value);
    if (!q.exec())
        return out;
    while (q.next())
        out.append(readFact(q));
    return out;
}

QList<Fact> MemoryStore::facts() const {
    return query({}, {});
}

QList<Fact> MemoryStore::facts(FactState state) const {
    return query(QStringLiteral("WHERE state = ?"), {stateName(state)});
}

Fact MemoryStore::fact(qint64 id) const {
    const QList<Fact> found = query(QStringLiteral("WHERE id = ?"), {id});
    return found.isEmpty() ? Fact{} : found.first();
}

qint64 MemoryStore::insert(const Fact& f) {
    // El que sustituye a otro sigue fijado, importante y en su apartado.
    const Fact old = f.replaces > 0 ? fact(f.replaces) : Fact{};
    const Section place = f.section != Section::None ? f.section
                          : old.id != 0              ? old.section
                                                     : guessSection(f.sentence);
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral(
        "INSERT INTO facts (subject, attribute, value, sentence, state, origin, quote, conversation_id,"
        " message_id, replaces, created_at, confirmed_at, pinned, section, important)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(f.subject);
    q.addBindValue(f.attribute);
    q.addBindValue(f.value);
    q.addBindValue(f.sentence);
    q.addBindValue(stateName(f.state));
    q.addBindValue(originName(f.origin));
    q.addBindValue(f.quote);
    q.addBindValue(idOrNull(f.conversationId));
    q.addBindValue(idOrNull(f.messageId));
    q.addBindValue(idOrNull(f.replaces));
    q.addBindValue(stamp(f.createdAt));
    q.addBindValue(f.confirmedAt.isValid() ? QVariant(stamp(f.confirmedAt)) : QVariant(QMetaType(QMetaType::QString)));
    q.addBindValue(f.pinned || old.pinned);
    // Nunca NULL: la columna no lo admite.
    q.addBindValue(place == Section::None ? QStringLiteral("") : sectionName(place));
    q.addBindValue(f.important || old.important);
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

bool MemoryStore::supersede(qint64 id, const QDateTime& when) {
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE facts SET state = 'superseded', superseded_at = ? WHERE id = ?"));
    q.addBindValue(stamp(when));
    q.addBindValue(id);
    return q.exec();
}

qint64 MemoryStore::propose(const Proposal& proposal, const QString& message, qint64 conversationId,
                            qint64 messageId, Verdict* verdict, const QDateTime& now) {
    const auto give = [&](Verdict v) {
        if (verdict)
            *verdict = v;
    };
    if (!isOpen()) {
        give(Verdict::Invalid);
        return 0;
    }
    Fact f;
    f.subject = subjectKey(proposal.subject);
    f.attribute = normalizeKeyPart(proposal.attribute);
    const QList<Fact> known = query(QStringLiteral("WHERE subject = ? AND attribute = ?"), {f.subject, f.attribute});
    qint64 current = 0;
    const Verdict v = judge(proposal, message, known, &current);
    give(v);
    // La persona pide recordar algo que ya estaba propuesto: eso es decir que sí.
    if (v == Verdict::Duplicate && proposal.explicitRequest) {
        const QString value = normalize(proposal.value);
        for (const Fact& k : known) {
            if (k.state == FactState::Candidate && normalize(k.value) == value && confirm(k.id, now)) {
                give(Verdict::Accepted);
                return k.id;
            }
        }
    }
    if (v != Verdict::Accepted)
        return 0;
    const QDateTime when = now.isValid() ? now : QDateTime::currentDateTimeUtc();
    f.value = proposal.value.trimmed();
    f.sentence = proposal.sentence.trimmed();
    f.quote = proposal.quote.trimmed();
    f.conversationId = conversationId;
    f.messageId = messageId;
    f.createdAt = when;
    f.origin = proposal.explicitRequest ? FactOrigin::Explicit : FactOrigin::Extracted;
    // Lo deducido es una propuesta, aunque sea una corrección: la persona
    // decide. Lo pedido por ella entra ya; si corrige (`current`), sustituye
    // al corregido, y si no, convive con lo que hubiera en su clave.
    if (!proposal.explicitRequest) {
        f.state = FactState::Candidate;
        f.replaces = current;
        return insert(f);
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (!db.transaction())
        return 0;
    f.state = FactState::Confirmed;
    f.confirmedAt = when;
    f.replaces = current;
    if ((current && !supersede(current, when))) {
        db.rollback();
        return 0;
    }
    const qint64 id = insert(f);
    if (!id || !db.commit()) {
        db.rollback();
        return 0;
    }
    return id;
}

qint64 MemoryStore::addManual(const QString& subject, const QString& attribute, const QString& value,
                              const QString& sentence, const QDateTime& now) {
    return writeManual(subject, attribute, value, sentence, 0, now);
}

qint64 MemoryStore::writeManual(const QString& subject, const QString& attribute, const QString& value,
                                const QString& sentence, qint64 replaces, const QDateTime& now) {
    if (!isOpen())
        return 0;
    Fact f;
    f.subject = subjectKey(subject);
    f.attribute = normalizeKeyPart(attribute);
    f.value = value.trimmed();
    f.sentence = sentence.trimmed();
    if (f.subject.isEmpty() || f.attribute.isEmpty() || f.value.isEmpty() || f.value.size() > kMaxValue ||
        f.sentence.isEmpty() || f.sentence.size() > kMaxSentence)
        return 0;
    const QDateTime when = now.isValid() ? now : QDateTime::currentDateTimeUtc();
    f.quote = f.sentence;  // lo escribió ella: su frase es la cita
    f.origin = FactOrigin::Manual;
    f.state = FactState::Confirmed;
    f.createdAt = when;
    f.confirmedAt = when;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (!db.transaction())
        return 0;
    f.replaces = replaces;
    if (f.replaces && !supersede(f.replaces, when)) {
        db.rollback();
        return 0;
    }
    const qint64 id = insert(f);
    if (!id || !db.commit()) {
        db.rollback();
        return 0;
    }
    return id;
}

qint64 MemoryStore::addLiteral(const QString& sentence, qint64 conversationId, qint64 messageId,
                               const QDateTime& now) {
    return addNote(sentence, Section::None, false, FactOrigin::Explicit, 0, conversationId, messageId, now);
}

qint64 MemoryStore::addNote(const QString& sentence, Section section, bool important, FactOrigin origin,
                            qint64 replaces, qint64 conversationId, qint64 messageId, const QDateTime& now) {
    const QString clean = sentence.simplified();
    if (!isOpen() || normalize(clean).isEmpty() || clean.size() > kMaxSentence)
        return 0;
    for (const Fact& known : facts(FactState::Confirmed))
        if (sameNote(known.sentence, clean))
            return 0;
    Fact f;
    f.subject = QStringLiteral("nota");
    f.attribute = QStringLiteral("m") + QString::number(messageId);  // cada una, su clave
    f.value = clean;
    f.sentence = clean;
    f.quote = clean;
    f.section = section;
    f.important = important;
    f.replaces = replaces;
    f.origin = origin;
    f.state = FactState::Confirmed;
    f.conversationId = conversationId;
    f.messageId = messageId;
    f.createdAt = now.isValid() ? now : QDateTime::currentDateTimeUtc();
    f.confirmedAt = f.createdAt;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (!db.transaction())
        return 0;
    const qint64 id = !replaces || supersede(replaces, f.createdAt) ? insert(f) : 0;
    if (!id || !db.commit()) {
        db.rollback();
        return 0;
    }
    return id;
}

qint64 MemoryStore::edit(qint64 id, const QString& value, const QString& sentence, const QDateTime& now) {
    const Fact old = fact(id);
    if (old.id == 0 || old.state != FactState::Confirmed)
        return 0;
    // Sustituye a ese, no a otro de su clave.
    return writeManual(old.subject, old.attribute, value, sentence, id, now);
}

bool MemoryStore::respell(qint64 id, const QString& sentence) {
    const Fact old = fact(id);
    const QString clean = sentence.simplified();
    if (old.id == 0 || old.state != FactState::Confirmed || clean.isEmpty() || clean.size() > kMaxSentence)
        return false;
    // En una nota el valor y la cita son la frase; en lo que sacó el extractor, no.
    const bool note = old.subject == QLatin1String("nota");
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE facts SET sentence = ?, quote = ?, value = ? WHERE id = ?"));
    q.addBindValue(clean);
    q.addBindValue(note || old.quote == old.sentence ? clean : old.quote);
    q.addBindValue(note ? clean : old.value);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool MemoryStore::setPinned(qint64 id, bool pinned) {
    if (!isOpen())
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE facts SET pinned = ? WHERE id = ? AND state = 'confirmed'"));
    q.addBindValue(pinned);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool MemoryStore::setPlace(qint64 id, Section section, bool important) {
    if (!isOpen())
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE facts SET section = ?, important = ? WHERE id = ? AND state = 'confirmed'"));
    q.addBindValue(section == Section::None ? QStringLiteral("") : sectionName(section));
    q.addBindValue(important);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool MemoryStore::confirm(qint64 id, const QDateTime& now) {
    const Fact candidate = fact(id);
    if (candidate.id == 0 || candidate.state != FactState::Candidate)
        return false;
    const QDateTime when = now.isValid() ? now : QDateTime::currentDateTimeUtc();
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (!db.transaction())
        return false;
    // Solo una corrección sustituye, y a quien corregía (si no lo sustituyó ya otro).
    const qint64 current = fact(candidate.replaces).state == FactState::Confirmed ? candidate.replaces : 0;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE facts SET state = 'confirmed', confirmed_at = ?, replaces = ?, pinned = ? WHERE id = ?"));
    q.addBindValue(stamp(when));
    q.addBindValue(idOrNull(current));
    q.addBindValue(current && fact(current).pinned);
    q.addBindValue(id);
    if ((current && !supersede(current, when)) || !q.exec() || !db.commit()) {
        db.rollback();
        return false;
    }
    return true;
}

bool MemoryStore::reject(qint64 id) {
    if (!isOpen())
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE facts SET state = 'rejected' WHERE id = ? AND state = 'candidate'"));
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool MemoryStore::forget(qint64 id) {
    if (!isOpen())
        return false;
    // El hecho y la cadena de lo que sustituyó.
    QList<qint64> chain;
    for (Fact f = fact(id); f.id != 0 && !chain.contains(f.id); f = fact(f.replaces))
        chain.append(f.id);
    if (chain.isEmpty())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM facts WHERE id = ?"));
    for (qint64 each : std::as_const(chain)) {
        q.addBindValue(each);
        if (!q.exec()) {
            db.rollback();
            return false;
        }
    }
    // Un candidato que pretendía sustituir a uno olvidado ya no sustituye nada.
    QSqlQuery unlink(db);
    unlink.prepare(QStringLiteral("UPDATE facts SET replaces = NULL WHERE replaces = ?"));
    for (qint64 each : std::as_const(chain)) {
        unlink.addBindValue(each);
        unlink.exec();
    }
    return db.commit();
}

bool MemoryStore::forgetAll() {
    if (!isOpen())
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("DELETE FROM facts")) && q.exec(QStringLiteral("DELETE FROM jobs"));
}

int MemoryStore::candidatesSince(const QDateTime& since) const {
    if (!isOpen())
        return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM facts WHERE origin = 'extracted' AND created_at >= ?"));
    q.addBindValue(stamp(since));
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

int MemoryStore::expireCandidates(const QDateTime& before) {
    if (!isOpen())
        return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE facts SET state = 'rejected' WHERE state = 'candidate' AND created_at < ?"));
    q.addBindValue(stamp(before));
    return q.exec() ? q.numRowsAffected() : 0;
}

void MemoryStore::conversationRemoved(qint64 conversationId) {
    if (!isOpen() || conversationId <= 0)
        return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral(
        "UPDATE facts SET conversation_id = NULL, message_id = NULL WHERE conversation_id = ?"));
    q.addBindValue(conversationId);
    q.exec();
    QSqlQuery jobs(QSqlDatabase::database(m_connection));
    jobs.prepare(QStringLiteral("DELETE FROM jobs WHERE conversation_id = ? AND state IN ('pending', 'failed')"));
    jobs.addBindValue(conversationId);
    jobs.exec();
}

void MemoryStore::markUsed(const QList<qint64>& ids, const QDateTime& now) {
    if (!isOpen() || ids.isEmpty())
        return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE facts SET uses = uses + 1, last_used_at = ? WHERE id = ?"));
    const QString when = stamp(now);
    for (qint64 id : ids) {
        q.addBindValue(when);
        q.addBindValue(id);
        q.exec();
    }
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
