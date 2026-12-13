#include "hexcore/remote/remote_account.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPasswordDigestor>
#include <QPointer>
#include <QRandomGenerator>
#include <QSaveFile>

#include <algorithm>

namespace hexcore {

namespace {

// Intentos fallidos desde una dirección antes de hacerla esperar.
constexpr int kFreeFailures = 5;
// Lo más que se hace esperar.
constexpr int kMaxWaitSeconds = 300;
// Fallos entre todas las direcciones antes de hacerlas esperar a todas, y el
// rato sin ninguno tras el que esa cuenta vuelve a cero.
constexpr int kFreeFailuresInAll = 20;
constexpr int kQuietSeconds = 900;
// Direcciones de las que se lleva la cuenta: pasadas estas, se olvidan las que
// no están esperando.
constexpr int kMaxPeers = 2048;
// Comprobaciones esperando turno en `checkAsync`.
constexpr int kMaxPending = 8;
constexpr int kMinPassword = 10;
constexpr int kMaxUser = 40;

QByteArray derive(const QString& password, const QByteArray& salt, int iterations) {
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, password.toUtf8(), salt, iterations, 32);
}

// A partir del fallo número `free`: 5 s, luego 10, 20… hasta cinco minutos.
int waitAfter(int count, int free) {
    return std::min(kMaxWaitSeconds, 5 << std::min(6, count - free));
}

bool sameBytes(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

}

RemoteAccount::RemoteAccount(QObject* parent) : QObject(parent) {
    m_pool.setMaxThreadCount(1);
}

// Lo que se esté derivando acaba antes de que esto deje de existir.
RemoteAccount::~RemoteAccount() {
    m_pool.waitForDone();
}

void RemoteAccount::open(const QString& file) {
    m_file = file;
    m_user.clear();
    m_salt.clear();
    m_hash.clear();
    m_storedIterations = 0;
    QFile in(file);
    if (in.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(in.readAll()).object();
        const QString user = o.value(QLatin1String("user")).toString();
        const QByteArray salt = QByteArray::fromHex(o.value(QLatin1String("salt")).toString().toLatin1());
        const QByteArray hash = QByteArray::fromHex(o.value(QLatin1String("pbkdf2_sha256")).toString().toLatin1());
        const int iterations = o.value(QLatin1String("iterations")).toInt();
        if (!user.isEmpty() && salt.size() >= 16 && hash.size() == 32 && iterations > 0) {
            m_user = user;
            m_salt = salt;
            m_hash = hash;
            m_storedIterations = iterations;
        }
    }
    emit changed();
}

QString RemoteAccount::problem(const QString& user, const QString& password) {
    const QString name = user.trimmed();
    if (name.isEmpty() || name.size() > kMaxUser)
        return QStringLiteral("user");
    if (password.size() < kMinPassword)
        return QStringLiteral("password");
    return {};
}

void RemoteAccount::store(const QString& user, const QString& password) {
    QByteArray salt(16, Qt::Uninitialized);
    for (char& c : salt)
        c = char(QRandomGenerator::system()->bounded(256));
    m_user = user.trimmed();
    m_salt = salt;
    m_storedIterations = m_iterations;
    m_hash = derive(password, salt, m_storedIterations);
    m_failures.clear();
    m_allFailures = {};
    save();
}

bool RemoteAccount::create(const QString& user, const QString& password) {
    if (exists() || !problem(user, password).isEmpty())
        return false;
    store(user, password);
    emit changed();
    return true;
}

bool RemoteAccount::change(const QString& user, const QString& password) {
    if (!problem(user, password).isEmpty())
        return false;
    store(user, password);
    emit changed();
    emit replaced();
    return true;
}

void RemoteAccount::reset() {
    if (!exists())
        return;
    m_user.clear();
    m_salt.clear();
    m_hash.clear();
    m_storedIterations = 0;
    m_failures.clear();
    m_allFailures = {};
    if (!m_file.isEmpty())
        QFile::remove(m_file);
    emit changed();
    emit replaced();
}

bool RemoteAccount::mustWait(const QString& peer, const QDateTime& now, int* seconds) const {
    QDateTime until = m_allFailures.until;
    const auto own = m_failures.constFind(peer);
    if (own != m_failures.cend() && own->until.isValid() && (!until.isValid() || own->until > until))
        until = own->until;
    if (!until.isValid() || now >= until)
        return false;
    if (seconds)
        *seconds = int(std::max<qint64>(1, now.secsTo(until)));
    return true;
}

RemoteAccount::Result RemoteAccount::settle(const QString& user, const QByteArray& derived, const QString& peer,
                                            const QDateTime& now) {
    const bool ok = exists() && user.trimmed().compare(m_user, Qt::CaseInsensitive) == 0 && sameBytes(derived, m_hash);
    if (ok) {
        m_failures.remove(peer);
        return Result::Ok;
    }
    // Esa dirección: a partir del quinto fallo, a esperar.
    if (m_failures.size() >= kMaxPeers)
        m_failures.removeIf([&](QHash<QString, Failures>::iterator entry) {
            return !entry.value().until.isValid() || entry.value().until <= now;
        });
    Failures& f = m_failures[peer];
    if (++f.count >= kFreeFailures)
        f.until = now.addSecs(waitAfter(f.count, kFreeFailures));
    // Y todas juntas: quien cambia de dirección en cada intento también espera.
    if (m_lastFailure.isValid() && m_lastFailure.secsTo(now) > kQuietSeconds)
        m_allFailures = {};
    m_lastFailure = now;
    if (++m_allFailures.count >= kFreeFailuresInAll)
        m_allFailures.until = now.addSecs(waitAfter(m_allFailures.count, kFreeFailuresInAll));
    return Result::Wrong;
}

RemoteAccount::Result RemoteAccount::check(const QString& user, const QString& password, const QString& peer,
                                           int* seconds) {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (mustWait(peer, now, seconds))
        return Result::Wait;
    return settle(user, exists() ? derive(password, m_salt, m_storedIterations) : QByteArray(), peer, now);
}

void RemoteAccount::checkAsync(const QString& user, const QString& password, const QString& peer, QObject* context,
                               Done done) {
    const QPointer<QObject> alive(context);
    const auto answer = [alive, done](Result result, int seconds) {
        if (alive)
            done(result, seconds);
    };
    int seconds = 0;
    const bool waits = mustWait(peer, QDateTime::currentDateTimeUtc(), &seconds);
    // Sin sitio en la cola: que vuelva a probar, sin gastar una derivación.
    if (waits || !exists() || m_pending >= kMaxPending) {
        const Result result = waits || exists() ? Result::Wait : settle(user, {}, peer, QDateTime::currentDateTimeUtc());
        QMetaObject::invokeMethod(context, [answer, result, seconds] { answer(result, std::max(seconds, 1)); },
                                  Qt::QueuedConnection);
        return;
    }
    ++m_pending;
    const QByteArray salt = m_salt;
    const int iterations = m_storedIterations;
    m_pool.start([this, user, password, peer, salt, iterations, answer] {
        const QByteArray derived = derive(password, salt, iterations);
        QMetaObject::invokeMethod(this, [this, user, peer, derived, answer] {
            --m_pending;
            const QDateTime now = QDateTime::currentDateTimeUtc();
            // Mientras esperaba turno pudo tocarle esperar: entonces no cuenta.
            int wait = 0;
            if (mustWait(peer, now, &wait))
                answer(Result::Wait, wait);
            else
                answer(settle(user, derived, peer, now), 0);
        }, Qt::QueuedConnection);
    });
}

void RemoteAccount::save() const {
    if (m_file.isEmpty())
        return;
    QSaveFile out(m_file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(QJsonObject{{QLatin1String("format"), QLatin1String("hex-remote-account")},
                                        {QLatin1String("version"), 1},
                                        {QLatin1String("user"), m_user},
                                        {QLatin1String("salt"), QString::fromLatin1(m_salt.toHex())},
                                        {QLatin1String("iterations"), m_storedIterations},
                                        {QLatin1String("pbkdf2_sha256"), QString::fromLatin1(m_hash.toHex())}})
                  .toJson());
    out.commit();
}

}
