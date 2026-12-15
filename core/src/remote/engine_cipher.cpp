#include "hexcore/remote/engine_cipher.hpp"

#include <QFile>
#include <QSaveFile>
#include <QtEndian>

#include <sodium.h>

namespace hexcore {

namespace {

const QByteArray kMagic("HXE1");
// Entra en la mezcla de las claves: otro protocolo no saca las mismas.
const QByteArray kContext("hex-core engine link v1");
constexpr qsizetype kKey = crypto_scalarmult_BYTES;
constexpr qsizetype kHeader = crypto_secretstream_xchacha20poly1305_HEADERBYTES;
constexpr qsizetype kTag = crypto_secretstream_xchacha20poly1305_ABYTES;
// Lo que cabe en una trama, en claro.
constexpr qsizetype kMaxFrame = 64 * 1024;
// Lo que se guarda de quien aún no tiene claves.
constexpr qsizetype kMaxWaiting = 1024 * 1024;

static_assert(crypto_scalarmult_SCALARBYTES == 32 && crypto_scalarmult_BYTES == 32);
static_assert(crypto_secretstream_xchacha20poly1305_KEYBYTES == 32);

bool sodium() {
    static const bool ok = sodium_init() >= 0;
    return ok;
}

unsigned char* bytes(QByteArray& data) {
    return reinterpret_cast<unsigned char*>(data.data());
}

const unsigned char* bytes(const QByteArray& data) {
    return reinterpret_cast<const unsigned char*>(data.constData());
}

void wipe(QByteArray& secret) {
    if (!secret.isEmpty())
        sodium_memzero(secret.data(), size_t(secret.size()));
    secret.clear();
}

// El secreto compartido de una clave secreta con una pública; vacío si la
// pública es de las que dan siempre lo mismo.
QByteArray shared(const QByteArray& secret, const QByteArray& publicKey) {
    QByteArray out(kKey, Qt::Uninitialized);
    if (secret.size() != kKey || publicKey.size() != kKey || crypto_scalarmult(bytes(out), bytes(secret), bytes(publicKey)) != 0)
        return {};
    return out;
}

EngineCipher::Identity fromSecret(const QByteArray& secret) {
    EngineCipher::Identity identity;
    if (!sodium() || secret.size() != kKey)
        return identity;
    identity.secretKey = secret;
    identity.publicKey.resize(kKey);
    crypto_scalarmult_base(bytes(identity.publicKey), bytes(identity.secretKey));
    return identity;
}

}

EngineCipher::Identity EngineCipher::newIdentity() {
    if (!sodium())
        return {};
    QByteArray secret(kKey, Qt::Uninitialized);
    randombytes_buf(secret.data(), size_t(secret.size()));
    return fromSecret(secret);
}

EngineCipher::Identity EngineCipher::identity(const QString& file) {
    if (file.isEmpty())
        return newIdentity();
    if (QFile in(file); in.open(QIODevice::ReadOnly)) {
        const Identity kept = fromSecret(QByteArray::fromBase64(in.read(256).trimmed()));
        if (kept.valid())
            return kept;
    }
    const Identity made = newIdentity();
    if (!made.valid())
        return made;
    QSaveFile out(file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(made.secretKey.toBase64() + '\n');
        if (out.commit())
            QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    return made;
}

EngineCipher EngineCipher::client(const QByteArray& expected) {
    EngineCipher cipher;
    const Identity once = newIdentity();
    if (!once.valid())
        return cipher;
    cipher.m_role = Role::Client;
    cipher.m_expected = expected;
    cipher.m_oncePublic = once.publicKey;
    cipher.m_onceSecret = once.secretKey;
    return cipher;
}

EngineCipher EngineCipher::server(const Identity& identity) {
    EngineCipher cipher;
    if (!sodium() || !identity.valid())
        return cipher;
    cipher.m_role = Role::Server;
    cipher.m_identity = identity;
    cipher.m_serverKey = identity.publicKey;
    return cipher;
}

QByteArray EngineCipher::greeting() const {
    return m_role == Role::Client ? kMagic + m_oncePublic : QByteArray();
}

bool EngineCipher::fail() {
    m_failed = true;
    m_txReady = m_rxReady = false;
    wipe(m_onceSecret);
    wipe(m_txKey);
    wipe(m_rxKey);
    wipe(m_tx);
    wipe(m_rx);
    m_in.clear();
    m_waiting.clear();
    return false;
}

// Las dos claves del flujo, de todo lo dicho en el saludo y los dos secretos.
bool EngineCipher::derive(const QByteArray& clientOnce, const QByteArray& serverOnce, const QByteArray& mixedOnce,
                          const QByteArray& mixedIdentity) {
    if (mixedOnce.size() != kKey || mixedIdentity.size() != kKey)
        return false;
    QByteArray all = kContext + clientOnce + m_serverKey + serverOnce + mixedOnce + mixedIdentity;
    QByteArray keys(2 * kKey, Qt::Uninitialized);
    crypto_generichash(bytes(keys), size_t(keys.size()), bytes(all), quint64(all.size()), nullptr, 0);
    // La primera mitad cifra lo que manda quien pide; la segunda, lo de quien presta.
    m_txKey = m_role == Role::Client ? keys.left(kKey) : keys.mid(kKey);
    m_rxKey = m_role == Role::Client ? keys.mid(kKey) : keys.left(kKey);
    wipe(all);
    wipe(keys);
    wipe(m_onceSecret);
    return true;
}

QByteArray EngineCipher::frames(const QByteArray& plain) {
    QByteArray out;
    auto* state = reinterpret_cast<crypto_secretstream_xchacha20poly1305_state*>(m_tx.data());
    for (qsizetype at = 0; at < plain.size(); at += kMaxFrame) {
        const qsizetype take = qMin(kMaxFrame, plain.size() - at);
        QByteArray frame(4 + take + kTag, Qt::Uninitialized);
        qToBigEndian(quint32(take + kTag), frame.data());
        crypto_secretstream_xchacha20poly1305_push(state, bytes(frame) + 4, nullptr, bytes(plain) + at, quint64(take),
                                                   nullptr, 0, 0);
        out += frame;
    }
    return out;
}

QByteArray EngineCipher::seal(const QByteArray& plain) {
    if (m_failed || m_role == Role::None || plain.isEmpty())
        return {};
    if (m_txReady)
        return frames(plain);
    if (m_waiting.size() + plain.size() > kMaxWaiting) {
        fail();
        return {};
    }
    m_waiting += plain;
    return {};
}

// Las tramas enteras que haya en `m_in`.
bool EngineCipher::open(QByteArray* plain) {
    auto* state = reinterpret_cast<crypto_secretstream_xchacha20poly1305_state*>(m_rx.data());
    while (m_in.size() >= 4) {
        const qsizetype size = qFromBigEndian<quint32>(m_in.constData());
        if (size < kTag || size > kMaxFrame + kTag)
            return false;
        if (m_in.size() < 4 + size)
            break;
        QByteArray clear(size - kTag, Qt::Uninitialized);
        unsigned char tag = 0;
        if (crypto_secretstream_xchacha20poly1305_pull(state, bytes(clear), nullptr, &tag, bytes(m_in) + 4,
                                                       quint64(size), nullptr, 0) != 0)
            return false;
        m_in.remove(0, 4 + size);
        *plain += clear;
    }
    return true;
}

bool EngineCipher::feed(const QByteArray& received, QByteArray* plain, QByteArray* reply) {
    if (m_failed || m_role == Role::None)
        return fail();
    m_in += received;

    // Quien presta: el saludo de quien pide, y contesta con sus claves.
    if (m_role == Role::Server && !m_txReady) {
        if (m_in.size() < kMagic.size() + kKey)
            return m_in.startsWith(m_in.size() < kMagic.size() ? kMagic.left(m_in.size()) : kMagic) || fail();
        if (!m_in.startsWith(kMagic))
            return fail();
        const QByteArray clientOnce = m_in.mid(kMagic.size(), kKey);
        m_in.remove(0, kMagic.size() + kKey);
        const Identity once = newIdentity();
        if (!derive(clientOnce, once.publicKey, shared(once.secretKey, clientOnce),
                    shared(m_identity.secretKey, clientOnce)))
            return fail();
        m_tx.resize(qsizetype(crypto_secretstream_xchacha20poly1305_statebytes()));
        QByteArray header(kHeader, Qt::Uninitialized);
        crypto_secretstream_xchacha20poly1305_init_push(
            reinterpret_cast<crypto_secretstream_xchacha20poly1305_state*>(m_tx.data()), bytes(header), bytes(m_txKey));
        wipe(m_txKey);
        m_txReady = true;
        *reply += m_identity.publicKey + once.publicKey + header + frames(std::exchange(m_waiting, {}));
    }

    // Quien pide: las claves de quien presta, y ya puede mandar.
    if (m_role == Role::Client && !m_txReady) {
        if (m_in.size() < 2 * kKey + kHeader)
            return true;
        m_serverKey = m_in.left(kKey);
        const QByteArray serverOnce = m_in.mid(kKey, kKey);
        const QByteArray theirHeader = m_in.mid(2 * kKey, kHeader);
        m_in.remove(0, 2 * kKey + kHeader);
        if (!m_expected.isEmpty()
            && (m_expected.size() != kKey || sodium_memcmp(m_expected.constData(), m_serverKey.constData(), kKey) != 0)) {
            m_mismatch = true;
            return fail();
        }
        const QByteArray mixedOnce = shared(m_onceSecret, serverOnce);
        const QByteArray mixedIdentity = shared(m_onceSecret, m_serverKey);
        if (!derive(m_oncePublic, serverOnce, mixedOnce, mixedIdentity))
            return fail();
        m_tx.resize(qsizetype(crypto_secretstream_xchacha20poly1305_statebytes()));
        m_rx.resize(m_tx.size());
        QByteArray header(kHeader, Qt::Uninitialized);
        crypto_secretstream_xchacha20poly1305_init_push(
            reinterpret_cast<crypto_secretstream_xchacha20poly1305_state*>(m_tx.data()), bytes(header), bytes(m_txKey));
        if (crypto_secretstream_xchacha20poly1305_init_pull(
                reinterpret_cast<crypto_secretstream_xchacha20poly1305_state*>(m_rx.data()), bytes(theirHeader),
                bytes(m_rxKey)) != 0)
            return fail();
        wipe(m_txKey);
        wipe(m_rxKey);
        m_txReady = m_rxReady = true;
        *reply += header + frames(std::exchange(m_waiting, {}));
    }

    // Quien presta: la cabecera del flujo de quien pide.
    if (m_role == Role::Server && !m_rxReady) {
        if (m_in.size() < kHeader)
            return true;
        m_rx.resize(qsizetype(crypto_secretstream_xchacha20poly1305_statebytes()));
        if (crypto_secretstream_xchacha20poly1305_init_pull(
                reinterpret_cast<crypto_secretstream_xchacha20poly1305_state*>(m_rx.data()), bytes(m_in),
                bytes(m_rxKey)) != 0)
            return fail();
        m_in.remove(0, kHeader);
        wipe(m_rxKey);
        m_rxReady = true;
    }

    return open(plain) || fail();
}

}
