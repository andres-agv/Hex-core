#include "hexcore/studio/studio_store.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace hexcore::studio {

namespace {

constexpr int kSchema = 1;
const char* const kCreate[] = {
    "CREATE TABLE requests (id INTEGER PRIMARY KEY AUTOINCREMENT, kind TEXT NOT NULL, model TEXT NOT NULL,"
    " form TEXT NOT NULL, created_at TEXT NOT NULL)",
    "CREATE TABLE results (id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " request_id INTEGER NOT NULL REFERENCES requests(id) ON DELETE CASCADE,"
    " state TEXT NOT NULL, seed INTEGER NOT NULL DEFAULT -1, file TEXT NOT NULL DEFAULT '',"
    " width INTEGER NOT NULL DEFAULT 0, height INTEGER NOT NULL DEFAULT 0,"
    " frames INTEGER NOT NULL DEFAULT 0, fps INTEGER NOT NULL DEFAULT 0, steps INTEGER NOT NULL DEFAULT 0,"
    " bytes INTEGER NOT NULL DEFAULT 0, ms INTEGER NOT NULL DEFAULT 0, error TEXT NOT NULL DEFAULT '')",
    "CREATE INDEX results_request ON results(request_id)",
    "CREATE INDEX results_state ON results(state)",
    "CREATE TABLE models (file TEXT PRIMARY KEY, announced TEXT NOT NULL)",
};
const QLatin1String kResultColumns(
    "id, request_id, state, seed, file, width, height, frames, fps, steps, bytes, ms, error");

Result resultFrom(const QSqlQuery& q) {
    Result r;
    r.id = q.value(0).toLongLong();
    r.requestId = q.value(1).toLongLong();
    r.state = stateOf(q.value(2).toString());
    r.seed = q.value(3).toLongLong();
    r.file = q.value(4).toString();
    r.width = q.value(5).toInt();
    r.height = q.value(6).toInt();
    r.frames = q.value(7).toInt();
    r.fps = q.value(8).toInt();
    r.steps = q.value(9).toInt();
    r.bytes = q.value(10).toLongLong();
    r.ms = q.value(11).toLongLong();
    r.error = q.value(12).toString();
    return r;
}

Request requestFrom(const QSqlQuery& q) {
    Request r;
    r.id = q.value(0).toLongLong();
    r.kind = q.value(1).toString();
    r.model = q.value(2).toString();
    r.form = Form::fromJson(QJsonDocument::fromJson(q.value(3).toString().toUtf8()).object());
    r.createdAt = QDateTime::fromString(q.value(4).toString(), Qt::ISODateWithMs);
    return r;
}

QString compact(const QJsonObject& json) {
    return QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));
}

}

StudioStore::StudioStore() : m_connection(QStringLiteral("studio-") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

StudioStore::~StudioStore() {
    if (QSqlDatabase::contains(m_connection)) {
        QSqlDatabase::database(m_connection, false).close();
        QSqlDatabase::removeDatabase(m_connection);
    }
}

bool StudioStore::isOpen() const {
    return QSqlDatabase::contains(m_connection) && QSqlDatabase::database(m_connection, false).isOpen();
}

bool StudioStore::open(const QString& dataFolder, QString* error) {
    const auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        QSqlDatabase::database(m_connection, false).close();
        return false;
    };
    m_temporary.reset();
    if (dataFolder.isEmpty()) {
        m_temporary = std::make_unique<QTemporaryDir>();
        m_folder = m_temporary->path();
    } else {
        m_folder = QDir(dataFolder).filePath(QStringLiteral("studio"));
    }
    QSqlDatabase db = QSqlDatabase::contains(m_connection)
                          ? QSqlDatabase::database(m_connection, false)
                          : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    db.close();
    if (!QDir().mkpath(QDir(m_folder).filePath(QStringLiteral("inputs"))))
        return fail(QStringLiteral("no se pudo crear %1").arg(m_folder));
    db.setDatabaseName(dataFolder.isEmpty() ? QStringLiteral(":memory:")
                                            : QDir(dataFolder).filePath(QStringLiteral("studio.db")));
    if (!db.open())
        return fail(db.lastError().text());
    QSqlQuery query(db);
    query.exec(QStringLiteral("PRAGMA journal_mode = WAL"));
    query.exec(QStringLiteral("PRAGMA synchronous = NORMAL"));
    query.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next())
        return fail(query.lastError().text());
    const int version = query.value(0).toInt();
    query.finish();
    if (version > kSchema)
        return fail(QStringLiteral("studio.db es de una versión más nueva de Hex-core"));
    if (version == 0) {
        if (!db.transaction())
            return fail(db.lastError().text());
        for (const char* statement : kCreate)
            if (!query.exec(QString::fromLatin1(statement))) {
                const QString why = query.lastError().text();
                db.rollback();
                return fail(why);
            }
        if (!query.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchema)) || !db.commit())
            return fail(db.lastError().text());
    }
    query.exec(QStringLiteral("UPDATE results SET state = 'pending' WHERE state = 'running'"));
    return true;
}

QString StudioStore::path(const QString& name) const {
    // Solo nombres suyos: ni rutas ni subir de carpeta.
    const QString bare = name.startsWith(QLatin1String("inputs/")) ? name.mid(7) : name;
    if (bare.isEmpty() || bare != QFileInfo(bare).fileName() || bare == QLatin1String(".."))
        return {};
    return QDir(m_folder).filePath(name);
}

qint64 StudioStore::add(const QString& kind, const QString& model, const Form& form, int variants, QString* error) {
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    const auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        db.rollback();
        return qint64(0);
    };
    if (!isOpen() || !db.transaction())
        return fail(db.lastError().text());
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO requests (kind, model, form, created_at) VALUES (?, ?, ?, ?)"));
    q.addBindValue(kind);
    q.addBindValue(model);
    q.addBindValue(compact(form.toJson()));
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    if (!q.exec())
        return fail(q.lastError().text());
    const qint64 id = q.lastInsertId().toLongLong();
    for (int i = 0; i < qMax(1, variants); ++i) {
        q.prepare(QStringLiteral("INSERT INTO results (request_id, state, seed) VALUES (?, 'pending', ?)"));
        q.addBindValue(id);
        // Con semilla puesta, cada variante la siguiente: iguales no servirían.
        q.addBindValue(form.seed < 0 ? qint64(-1) : form.seed + i);
        if (!q.exec())
            return fail(q.lastError().text());
    }
    if (!db.commit())
        return fail(db.lastError().text());
    return id;
}

qint64 StudioStore::addVariant(qint64 request) {
    if (!isOpen() || !this->request(request))
        return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO results (request_id, state) VALUES (?, 'pending')"));
    q.addBindValue(request);
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

QList<Request> StudioStore::requests() const {
    QList<Request> out;
    if (!isOpen())
        return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    QHash<qint64, qsizetype> at;
    q.exec(QStringLiteral("SELECT id, kind, model, form, created_at FROM requests ORDER BY id DESC"));
    while (q.next()) {
        out.append(requestFrom(q));
        at.insert(out.last().id, out.size() - 1);
    }
    q.exec(QStringLiteral("SELECT %1 FROM results ORDER BY id").arg(kResultColumns));
    while (q.next()) {
        const Result result = resultFrom(q);
        if (const auto it = at.constFind(result.requestId); it != at.cend())
            out[*it].results.append(result);
    }
    return out;
}

std::optional<Request> StudioStore::request(qint64 id) const {
    if (!isOpen())
        return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT id, kind, model, form, created_at FROM requests WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec() || !q.next())
        return {};
    Request out = requestFrom(q);
    q.prepare(QStringLiteral("SELECT %1 FROM results WHERE request_id = ? ORDER BY id").arg(kResultColumns));
    q.addBindValue(id);
    q.exec();
    while (q.next())
        out.results.append(resultFrom(q));
    return out;
}

std::optional<Result> StudioStore::result(qint64 id) const {
    if (!isOpen())
        return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT %1 FROM results WHERE id = ?").arg(kResultColumns));
    q.addBindValue(id);
    if (!q.exec() || !q.next())
        return {};
    return resultFrom(q);
}

std::optional<Result> StudioStore::next() const {
    if (!isOpen())
        return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (!q.exec(QStringLiteral("SELECT %1 FROM results WHERE state = 'pending' ORDER BY id LIMIT 1").arg(kResultColumns)) ||
        !q.next())
        return {};
    return resultFrom(q);
}

int StudioStore::pending() const {
    if (!isOpen())
        return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("SELECT COUNT(*) FROM results WHERE state = 'pending'")) && q.next() ? q.value(0).toInt() : 0;
}

bool StudioStore::update(const Result& r) {
    if (!isOpen())
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE results SET state = ?, seed = ?, file = ?, width = ?, height = ?, frames = ?,"
                             " fps = ?, steps = ?, bytes = ?, ms = ?, error = ? WHERE id = ?"));
    q.addBindValue(stateName(r.state));
    q.addBindValue(r.seed);
    // Una cadena nula iría como NULL, y la columna no lo admite.
    q.addBindValue(r.file.isNull() ? QStringLiteral("") : r.file);
    for (const int value : {r.width, r.height, r.frames, r.fps, r.steps})
        q.addBindValue(value);
    q.addBindValue(r.bytes);
    q.addBindValue(r.ms);
    q.addBindValue(r.error.isNull() ? QStringLiteral("") : r.error);
    q.addBindValue(r.id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool StudioStore::removeResult(qint64 id) {
    const std::optional<Result> old = result(id);
    if (!old)
        return false;
    const std::optional<Request> owner = request(old->requestId);
    if (owner && owner->results.size() <= 1)
        return removeRequest(owner->id);
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM results WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec())
        return false;
    if (const QString file = path(old->file); !file.isEmpty()) {
        QFile::remove(file);
        QFile::remove(file + QStringLiteral(".jpg"));
    }
    return true;
}

bool StudioStore::removeRequest(qint64 id) {
    const std::optional<Request> old = request(id);
    if (!old)
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM requests WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec())
        return false;
    for (const Result& result : old->results)
        if (const QString file = path(result.file); !file.isEmpty()) {
            QFile::remove(file);
            QFile::remove(file + QStringLiteral(".jpg"));   // la miniatura de un video
        }
    dropInputs(old->form.inputs());
    return true;
}

// Las imágenes de partida que ya no usa ninguna petición.
void StudioStore::dropInputs(const QStringList& names) {
    if (names.isEmpty())
        return;
    QStringList used;
    for (const Request& request : requests())
        used += request.form.inputs();
    for (const QString& name : names)
        if (!used.contains(name))
            if (const QString file = path(name); !file.isEmpty())
                QFile::remove(file);
}

QString StudioStore::importPicture(const QString& source, QString* error) {
    QImageReader reader(source);
    QFile file(source);
    if (!reader.canRead() || !file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = reader.errorString();
        return {};
    }
    const QByteArray bytes = file.readAll();
    const QString name = QStringLiteral("inputs/%1.%2").arg(
        QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex()),
        QString::fromLatin1(reader.format()));
    const QString target = path(name);
    if (!QFileInfo::exists(target) && !QFile::copy(source, target)) {
        if (error)
            *error = QStringLiteral("no se pudo copiar a %1").arg(target);
        return {};
    }
    return name;
}

QString StudioStore::nameFor(const Result& result, const QString& suffix) const {
    return QStringLiteral("hex-%1-%2.%3")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")))
        .arg(result.id)
        .arg(suffix);
}

QJsonObject StudioStore::announcement(const QString& model) const {
    if (!isOpen())
        return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT announced FROM models WHERE file = ?"));
    q.addBindValue(QFileInfo(model).fileName());
    return q.exec() && q.next() ? QJsonDocument::fromJson(q.value(0).toString().toUtf8()).object() : QJsonObject();
}

void StudioStore::keepAnnouncement(const QString& model, const QJsonObject& announced) {
    if (!isOpen() || announced.isEmpty())
        return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO models (file, announced) VALUES (?, ?)"));
    q.addBindValue(QFileInfo(model).fileName());
    q.addBindValue(compact(announced));
    q.exec();
}

}
