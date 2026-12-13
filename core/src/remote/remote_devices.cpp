#include "hexcore/remote/remote_devices.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>

namespace hexcore {

namespace {

// Tras tantos intentos con una clave de emparejamiento mala, se retira.
constexpr int kMaxFailures = 5;

QString randomKey(int bytes) {
    QByteArray raw(bytes, Qt::Uninitialized);
    QRandomGenerator* random = QRandomGenerator::system();
    for (int i = 0; i < bytes; ++i)
        raw[i] = char(random->bounded(256));
    return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QByteArray hashOf(const QString& key) {
    return QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256);
}

// Comparación que tarda lo mismo acierte o no.
bool sameHash(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

}

RemoteDevices::RemoteDevices(QObject* parent) : QObject(parent) {}

void RemoteDevices::open(const QString& file) {
    m_file = file;
    m_devices.clear();
    QFile in(file);
    if (in.open(QIODevice::ReadOnly)) {
        const QJsonArray list = QJsonDocument::fromJson(in.readAll()).object().value(QLatin1String("devices")).toArray();
        for (const QJsonValue& value : list) {
            const QJsonObject o = value.toObject();
            Device d;
            d.id = o.value(QLatin1String("id")).toString();
            d.name = o.value(QLatin1String("name")).toString();
            d.paired = QDateTime::fromString(o.value(QLatin1String("paired")).toString(), Qt::ISODate);
            d.lastSeen = QDateTime::fromString(o.value(QLatin1String("last_seen")).toString(), Qt::ISODate);
            d.keyHash = QByteArray::fromHex(o.value(QLatin1String("key_sha256")).toString().toLatin1());
            if (!d.id.isEmpty() && d.keyHash.size() == 32)
                m_devices.append(d);
        }
    }
    emit changed();
}

void RemoteDevices::save() const {
    if (m_file.isEmpty())
        return;
    QJsonArray list;
    for (const Device& d : m_devices)
        list.append(QJsonObject{{QLatin1String("id"), d.id},
                                {QLatin1String("name"), d.name},
                                {QLatin1String("paired"), d.paired.toString(Qt::ISODate)},
                                {QLatin1String("last_seen"), d.lastSeen.toString(Qt::ISODate)},
                                {QLatin1String("key_sha256"), QString::fromLatin1(d.keyHash.toHex())}});
    QSaveFile out(m_file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(QJsonObject{{QLatin1String("format"), QLatin1String("hex-remote-devices")},
                                        {QLatin1String("version"), 1},
                                        {QLatin1String("devices"), list}})
                  .toJson());
    out.commit();
}

QString RemoteDevices::newPairingCode(int ttlSeconds) {
    m_code = randomKey(12);
    m_codeExpires = QDateTime::currentDateTimeUtc().addSecs(ttlSeconds);
    m_failures = 0;
    emit pairingChanged();
    return m_code;
}

QString RemoteDevices::pairingCode() const {
    if (m_code.isEmpty() || QDateTime::currentDateTimeUtc() >= m_codeExpires)
        return {};
    return m_code;
}

void RemoteDevices::dropPairingCode() {
    if (m_code.isEmpty())
        return;
    m_code.clear();
    m_codeExpires = {};
    emit pairingChanged();
}

QString RemoteDevices::pair(const QString& code, const QString& name, QString* error) {
    const QString current = pairingCode();
    if (current.isEmpty()) {
        if (error)
            *error = QStringLiteral("expired");
        return {};
    }
    if (!sameHash(hashOf(code), hashOf(current))) {
        if (++m_failures >= kMaxFailures)
            dropPairingCode();
        if (error)
            *error = QStringLiteral("wrong");
        return {};
    }
    // De un solo uso: el siguiente aparato necesita otro QR.
    dropPairingCode();
    return join(name);
}

QString RemoteDevices::join(const QString& name) {
    Device d;
    d.id = randomKey(6);
    d.name = name.trimmed().left(60);
    if (d.name.isEmpty())
        d.name = QStringLiteral("?");
    d.paired = QDateTime::currentDateTimeUtc();
    d.lastSeen = d.paired;
    const QString key = randomKey(32);
    d.keyHash = hashOf(key);
    m_devices.append(d);
    save();
    emit changed();
    return key;
}

QString RemoteDevices::check(const QString& key) {
    if (key.isEmpty())
        return {};
    const QByteArray hash = hashOf(key);
    for (Device& d : m_devices) {
        if (!sameHash(d.keyHash, hash))
            continue;
        const QDateTime now = QDateTime::currentDateTimeUtc();
        // Se guarda como mucho una vez por minuto: cada petición pasa por aquí.
        if (!d.lastSeen.isValid() || d.lastSeen.secsTo(now) >= 60) {
            d.lastSeen = now;
            save();
            emit changed();
        }
        return d.id;
    }
    return {};
}

void RemoteDevices::clear() {
    if (m_devices.isEmpty())
        return;
    const QList<Device> gone = m_devices;
    m_devices.clear();
    save();
    emit changed();
    for (const Device& d : gone)
        emit removed(d.id);
}

bool RemoteDevices::remove(const QString& id) {
    for (qsizetype i = 0; i < m_devices.size(); ++i) {
        if (m_devices.at(i).id != id)
            continue;
        m_devices.removeAt(i);
        save();
        emit changed();
        emit removed(id);
        return true;
    }
    return false;
}

}
