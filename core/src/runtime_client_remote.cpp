// RuntimeClient con el motor en otro equipo: en vez de lanzar `helios_runtime`
// se conecta al `EngineServer` de ese equipo, se presenta con su clave y el
// modelo que quiere, y a partir de ahí habla el protocolo de siempre por la
// conexión, cifrada (`EngineCipher`) y solo si contesta el equipo emparejado. El otro lado lanza un motor para esta conexión y lo cierra cuando
// se corta.

#include "hexcore/runtime_client.hpp"

#include <QFileInfo>
#include <QHostInfo>
#include <QJsonDocument>
#include <QTcpSocket>
#include <QUrl>

namespace hexcore {

namespace {

const QLatin1String kScheme("hex-engine:");
// Lo que se espera a cada dirección antes de probar la siguiente.
constexpr int kConnectMs = 4000;

QString& keyStore() {
    static QString key;
    return key;
}

QByteArray& serverKeyStore() {
    static QByteArray key;
    return key;
}

}

bool RuntimeClient::isRemote(const QString& program) {
    return program.startsWith(kScheme);
}

QString RuntimeClient::remoteAddress(const QStringList& hostPorts) {
    return kScheme + hostPorts.join(QLatin1Char(','));
}

void RuntimeClient::setRemoteKey(const QString& key) {
    keyStore() = key;
}

QString RuntimeClient::remoteKey() {
    return keyStore();
}

void RuntimeClient::setRemoteServerKey(const QByteArray& key) {
    serverKeyStore() = key;
}

QByteArray RuntimeClient::remoteServerKey() {
    return serverKeyStore();
}

void RuntimeClient::startRemote(const QString& program, const QStringList& arguments) {
    m_hosts = program.mid(kScheme.size()).split(QLatin1Char(','), Qt::SkipEmptyParts);
    m_remoteError.clear();
    // Del modelo, solo su nombre: el otro equipo lo busca en su carpeta. Del
    // resto, solo el contexto.
    QJsonObject hello{{QStringLiteral("hex_engine"), 1},
                      {QStringLiteral("op"), QStringLiteral("engine")},
                      {QStringLiteral("key"), remoteKey()},
                      {QStringLiteral("device"), QHostInfo::localHostName()}};
    const qsizetype modelAt = arguments.indexOf(QStringLiteral("--model"));
    if (modelAt >= 0 && modelAt + 1 < arguments.size())
        hello.insert(QStringLiteral("model"), QFileInfo(arguments.at(modelAt + 1)).fileName());
    const qsizetype ctxAt = arguments.indexOf(QStringLiteral("--ctx"));
    if (ctxAt >= 0 && ctxAt + 1 < arguments.size())
        hello.insert(QStringLiteral("ctx"), arguments.at(ctxAt + 1));
    m_hello = QJsonDocument(hello).toJson(QJsonDocument::Compact) + '\n';

    // Sin saber con qué equipo se habla no se conecta: valdría cualquiera.
    if (remoteServerKey().isEmpty()) {
        m_hosts.clear();
        m_remoteError = refusal(QStringLiteral("hex_not_paired"), {});
    }
    m_remoteOpen = true;
    m_connectTimer.setSingleShot(true);
    m_connectTimer.setInterval(kConnectMs);
    m_connectTimer.disconnect(this);
    connect(&m_connectTimer, &QTimer::timeout, this, [this] {
        if (m_socket && !m_remoteConnected) {
            m_socket->disconnect(this);
            m_socket->abort();
            connectNext();
        }
    });
    connectNext();
}

// Prueba la dirección siguiente; sin más que probar, no hay motor.
void RuntimeClient::connectNext() {
    if (!m_remoteOpen)
        return;
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket.release()->deleteLater();
    }
    if (m_hosts.isEmpty()) {
        // Salvo que ya se sepa algo mejor (contestó otro equipo, no hay con quién).
        if (m_remoteError.isEmpty())
            m_remoteError = tr("Could not reach the computer that lends the engine. Check that it is on and that "
                               "this one is on its network (or on Tailscale).");
        remoteEnded();
        return;
    }
    const QUrl url(QStringLiteral("hex://") + m_hosts.takeFirst());
    m_socket = std::make_unique<QTcpSocket>();
    QTcpSocket* socket = m_socket.get();
    m_cipher = EngineCipher::client(remoteServerKey());
    m_remoteConnected = false;
    connect(socket, &QTcpSocket::connected, this, [this, socket] {
        m_connectTimer.stop();
        m_remoteConnected = true;
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        // El saludo del cifrado; la presentación sale, ya cifrada, en cuanto
        // el otro equipo contesta con sus claves (`remoteRead`).
        socket->write(m_cipher.greeting());
        m_cipher.seal(m_hello);
    });
    connect(socket, &QTcpSocket::readyRead, this, &RuntimeClient::readEvents);
    connect(socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        // Sin llegar a conectar: la dirección siguiente. Ya conectado, el
        // corte lo cuenta `disconnected`.
        if (m_remoteConnected)
            return;
        m_connectTimer.stop();
        QMetaObject::invokeMethod(this, &RuntimeClient::connectNext, Qt::QueuedConnection);
    });
    connect(socket, &QTcpSocket::disconnected, this, [this] {
        readEvents();
        remoteEnded();
    });
    m_connectTimer.start();
    socket->connectToHost(url.host(), quint16(url.port(47870)));
}

// Lo que ha llegado, descifrado.
QByteArray RuntimeClient::remoteRead() {
    if (!m_socket)
        return {};
    const bool wasReady = m_cipher.ready();
    const bool wasFailed = m_cipher.failed();
    QByteArray plain;
    QByteArray reply;
    const bool good = m_cipher.feed(m_socket->readAll(), &plain, &reply);
    if (!reply.isEmpty())
        m_socket->write(reply);
    if (!wasReady && m_cipher.ready())
        m_remoteError.clear();
    // Cortar aquí mismo destruiría la conexión con quien llama a medias.
    if (!good && !wasFailed)
        QMetaObject::invokeMethod(this, &RuntimeClient::cipherFailed, Qt::QueuedConnection);
    return plain;
}

// Lo recibido no descifra: o no es el equipo emparejado, o alguien lo ha
// tocado por el camino. Esa conexión no vale.
void RuntimeClient::cipherFailed() {
    if (!m_remoteOpen || !m_socket || !m_cipher.failed())
        return;
    const bool another = m_cipher.mismatch();
    if (another)
        m_remoteError = tr("The computer that answered is not the one this was paired with. If Hex was reinstalled "
                           "there, forget it and pair them again in Settings › Engine and model.");
    m_connectTimer.stop();
    m_socket->disconnect(this);
    m_socket->abort();
    // Otro equipo en esa dirección (otra red con las mismas): la siguiente.
    if (another && m_state == State::Starting)
        connectNext();
    else
        remoteEnded();
}

// La conexión se cerró (o no se pudo abrir): como si el proceso terminara.
void RuntimeClient::remoteEnded() {
    if (!m_remoteOpen)
        return;
    m_remoteOpen = false;
    m_connectTimer.stop();
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket.release()->deleteLater();
    }
    if (m_state == State::Starting && !m_loadError.isEmpty() && noRoomOnCard(m_loadError))
        fail(tr("The graphics card of the other computer has no room for this model. If another program is using it, "
                "close it there and press Retry; if not, choose a smaller variant."));
    else if (m_state == State::Starting && !m_loadError.isEmpty())
        fail(tr("The engine could not load the model: %1").arg(m_loadError));
    else if (m_state == State::Starting)
        fail(m_remoteError.isEmpty() ? tr("The connection with the computer that lends the engine was cut before it was ready.")
                                     : m_remoteError);
    else if (m_state == State::Ready)
        m_state = State::Stopped;
    emit stopped();
}

// Por qué el otro equipo no presta su motor, en palabras de la persona.
QString RuntimeClient::refusal(const QString& code, const QString& message) const {
    if (code == QLatin1String("hex_not_paired"))
        return tr("The other computer does not know this one any more: pair them again in Settings › Engine and model.");
    if (code == QLatin1String("hex_no_model"))
        return tr("The other computer does not have the model %1.").arg(message);
    if (code == QLatin1String("hex_no_engine"))
        return tr("The other computer has no engine installed.");
    if (code == QLatin1String("hex_busy"))
        return tr("The other computer is using its engine and cannot lend it now.");
    return message.isEmpty() ? code : message;
}

}
