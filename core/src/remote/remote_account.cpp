#include "hexcore/remote/remote_account.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QSaveFile>

#include <algorithm>

namespace hexcore {

namespace {

// Intentos fallidos desde una dirección antes de hacerla esperar.
constexpr int kFreeFailures = 5;
// Lo más que se hace esperar.
constexpr int kMaxWaitSeconds = 300;
constexpr int kMinPassword = 6;
constexpr int kMaxUser = 40;

bool sameBytes(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

}

RemoteAccount::RemoteAccount(QObject* parent) : QObject(parent) {}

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

QByteArray RemoteAccount::derive(const QString& password, const QByteArray& salt, int iterations) const {
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, password.toUtf8(), salt, iterations, 32);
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
    if (!m_file.isEmpty())
        QFile::remove(m_file);
    emit changed();
    emit replaced();
}

RemoteAccount::Result RemoteAccount::check(const QString& user, const QString& password, const QString& peer,
                                           int* seconds) {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    Failures& f = m_failures[peer];
    if (f.until.isValid() && now < f.until) {
        if (seconds)
            *seconds = int(std::max<qint64>(1, now.secsTo(f.until)));
        return Result::Wait;
    }
    const bool ok = exists() && user.trimmed().compare(m_user, Qt::CaseInsensitive) == 0 &&
                    sameBytes(derive(password, m_salt, m_storedIterations), m_hash);
    if (ok) {
        m_failures.remove(peer);
        return Result::Ok;
    }
    // A partir del quinto fallo, 5 s, luego 10, 20… hasta cinco minutos.
    if (++f.count >= kFreeFailures) {
        const int wait = std::min(kMaxWaitSeconds, 5 << std::min(6, f.count - kFreeFailures));
        f.until = now.addSecs(wait);
    }
    return Result::Wrong;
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
