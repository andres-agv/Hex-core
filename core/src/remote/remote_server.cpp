#include "hexcore/remote/remote_server.hpp"

#include <QDateTime>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QFile>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include "hexcore/chat_session.hpp"
#include "hexcore/remote/remote_network.hpp"

namespace hexcore {

namespace {

// Lo más que se acepta en una petición: un mensaje con unas cuantas fotos.
constexpr qsizetype kMaxBody = 40 * 1024 * 1024;
// Y a quien aún no ha enseñado la clave de un aparato emparejado: lo que
// ocupa pedir entrar (nombre, usuario y contraseña), con holgura.
constexpr qsizetype kMaxUnpairedBody = 16 * 1024;
// Conexiones abiertas a la vez, desde una dirección y entre todas. Un móvil
// tiene una de eventos y, de paso, alguna petición suelta.
constexpr int kMaxPerPeer = 16;
constexpr int kMaxClients = 128;
// Cuántos puertos se prueban si el primero está ocupado.
constexpr int kPortTries = 10;

QByteArray resource(const QString& name) {
    QFile file(QStringLiteral(":/hexcore/remote/") + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}

RemoteServer::RemoteServer(ChatSession* chat, ConversationStore* store, QObject* parent)
    : QObject(parent), m_chat(chat), m_store(store) {
    connect(&m_devices, &RemoteDevices::changed, this, &RemoteServer::devicesChanged);
    connect(&m_devices, &RemoteDevices::removed, this, &RemoteServer::dropDevice);
    connect(&m_devices, &RemoteDevices::pairingChanged, this, &RemoteServer::updateQr);
    m_flush.setSingleShot(true);
    m_flush.setInterval(50);
    connect(&m_flush, &QTimer::timeout, this, &RemoteServer::flush);
    // Un comentario de vez en cuando para que nada por medio dé la conexión por muerta.
    m_heartbeat.setInterval(15000);
    connect(&m_heartbeat, &QTimer::timeout, this, [this] { toStreams(": ping\n\n"); });
    // Lo que dejó un Hex que murió sin recoger: archivos bajados para el móvil.
    const QDir old(downloadsFolder());
    for (const QFileInfo& entry : old.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (entry.lastModified().daysTo(QDateTime::currentDateTime()) >= 1)
            QDir(entry.absoluteFilePath()).removeRecursively();
    watchChat();
}

RemoteServer::~RemoteServer() {
    close();
    // Los archivos que se bajaron de la red para dárselos al móvil.
    for (const QString& folder : std::as_const(m_downloads))
        QDir(folder).removeRecursively();
}

int RemoteServer::streamsForTests() const {
    int n = 0;
    for (const Client& client : m_clients)
        n += client.stream;
    return n;
}

QString RemoteServer::downloadsFolder() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).filePath(QStringLiteral("Hex-core/remote"));
}

// Un trozo para cada móvil que escucha. Al que no lee y ya tiene demasiado
// guardado se le corta en vez de seguir acumulando.
void RemoteServer::toStreams(const QByteArray& bytes) {
    QList<QTcpSocket*> stuck;
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        if (!it->stream)
            continue;
        if (it.key()->bytesToWrite() > m_maxUnsent)
            stuck.append(it.key());
        else
            it.key()->write(bytes);
    }
    for (QTcpSocket* socket : std::as_const(stuck)) {
        m_clients.remove(socket);
        socket->abort();
        socket->deleteLater();
    }
    if (!stuck.isEmpty())
        emit devicesChanged();
}

void RemoteServer::openDevices(const QString& file) {
    m_devices.open(file);
}

void RemoteServer::setAccount(RemoteAccount* account) {
    if (m_account)
        disconnect(m_account, nullptr, this, nullptr);
    m_account = account;
    m_hadAccount = account && account->exists();
    if (!account)
        return;
    // Lo que entró sin cuenta, o con otra contraseña, ya no vale.
    if (!m_hadAccount)
        m_devices.clear();
    connect(account, &RemoteAccount::replaced, this, [this] { m_devices.clear(); });
    connect(account, &RemoteAccount::changed, this, [this] {
        const bool now = m_account->exists();
        if (now && !m_hadAccount)
            m_devices.clear();
        m_hadAccount = now;
    });
}

bool RemoteServer::listening() const {
    return m_server && m_server->isListening();
}

int RemoteServer::port() const {
    return listening() ? m_server->serverPort() : 0;
}

void RemoteServer::setLanEnabled(bool enabled) {
    if (enabled == m_lanEnabled)
        return;
    m_lanEnabled = enabled;
    applySwitches();
}

void RemoteServer::setTailscaleEnabled(bool enabled) {
    if (enabled == m_tailscaleEnabled)
        return;
    m_tailscaleEnabled = enabled;
    applySwitches();
}

// Con algún interruptor encendido se escucha; con los dos apagados, nada. Los
// que entraron por una forma que ya no está encendida se cortan.
void RemoteServer::applySwitches() {
    const bool wanted = m_lanEnabled || m_tailscaleEnabled;
    if (!wanted) {
        close();
    } else if (!listening()) {
        listen();
    } else {
        const auto sockets = m_clients.keys();
        for (QTcpSocket* socket : sockets) {
            const bool tailscale = m_clients.value(socket).tailscale;
            if (m_anyPeer || (tailscale ? m_tailscaleEnabled : m_lanEnabled))
                continue;
            m_clients.remove(socket);
            socket->abort();
            socket->deleteLater();
        }
        refreshAddresses();
        updateQr();
        emit devicesChanged();
    }
    emit listeningChanged();
}

void RemoteServer::listen() {
    close();
    refreshAddresses();
    m_server = std::make_unique<QTcpServer>();
    connect(m_server.get(), &QTcpServer::pendingConnectionAvailable, this, &RemoteServer::accept);
    m_error.clear();
    for (int i = 0; i < kPortTries; ++i) {
        if (m_server->listen(QHostAddress::Any, quint16(m_preferredPort + i)))
            break;
    }
    if (!m_server->isListening()) {
        m_error = m_server->errorString();
        qWarning().noquote() << "acceso externo: no se pudo escuchar:" << m_error;
        m_server.reset();
        return;
    }
    m_heartbeat.start();
    updateQr();
}

void RemoteServer::close() {
    m_heartbeat.stop();
    const auto sockets = m_clients.keys();
    m_clients.clear();
    for (QTcpSocket* socket : sockets) {
        socket->abort();
        socket->deleteLater();
    }
    m_server.reset();
    updateQr();
}

void RemoteServer::refreshAddresses() {
    const QStringList found = lanAddresses();
    const QString previous = m_address;
    const QString previousTailscale = m_tailscaleAddress;
    m_addresses = found;
    if (!found.contains(m_address))
        m_address = found.value(0);
    m_tailscaleAddress = tailscaleAddresses().value(0);
    emit addressesChanged();
    if (m_address != previous || m_tailscaleAddress != previousTailscale)
        updateQr();
}

void RemoteServer::setAddress(const QString& address) {
    if (!m_addresses.contains(address) || address == m_address)
        return;
    m_address = address;
    emit addressesChanged();
    updateQr();
}

QString RemoteServer::baseUrl() const {
    if (!listening() || !m_lanEnabled || m_address.isEmpty())
        return {};
    return QStringLiteral("http://%1:%2/").arg(m_address).arg(port());
}

QString RemoteServer::tailscaleUrl() const {
    if (!listening() || !m_tailscaleEnabled || m_tailscaleAddress.isEmpty())
        return {};
    return QStringLiteral("http://%1:%2/").arg(m_tailscaleAddress).arg(port());
}

void RemoteServer::updateQr() {
    const QString url = baseUrl();
    const QrImage qr = url.isEmpty() ? QrImage() : makeQr(url);
    m_qrPath = qr.path;
    m_qrSize = qr.size;
    const QString tailscale = tailscaleUrl();
    const QrImage tailscaleQr = tailscale.isEmpty() ? QrImage() : makeQr(tailscale);
    m_tailscaleQrPath = tailscaleQr.path;
    m_tailscaleQrSize = tailscaleQr.size;
    emit pairingChanged();
}

QVariantList RemoteServer::devices() const {
    QSet<QString> online;
    for (const Client& c : m_clients)
        if (c.stream)
            online.insert(c.device);
    QVariantList out;
    for (const RemoteDevices::Device& d : m_devices.devices())
        out.append(QVariantMap{{QStringLiteral("id"), d.id},
                               {QStringLiteral("name"), d.name},
                               {QStringLiteral("paired"), d.paired.toLocalTime()},
                               {QStringLiteral("lastSeen"), d.lastSeen.toLocalTime()},
                               {QStringLiteral("online"), online.contains(d.id)}});
    return out;
}

void RemoteServer::removeDevice(const QString& id) {
    m_devices.remove(id);
}

void RemoteServer::dropDevice(const QString& id) {
    const auto sockets = m_clients.keys();
    for (QTcpSocket* socket : sockets) {
        if (m_clients.value(socket).device != id)
            continue;
        m_clients.remove(socket);
        socket->abort();
        socket->deleteLater();
    }
}

void RemoteServer::accept() {
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        // Solo quien llega por una forma encendida.
        const bool tailscale = isTailscalePeer(socket->peerAddress());
        const bool allowed = tailscale ? m_tailscaleEnabled : m_lanEnabled && isLanPeer(socket->peerAddress());
        if (!m_anyPeer && !allowed) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        // Sin tope, abrir conexiones sin pedir nada agota la memoria.
        int fromPeer = 0;
        for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it)
            fromPeer += it.key()->peerAddress() == socket->peerAddress();
        if (fromPeer >= kMaxPerPeer || m_clients.size() >= kMaxClients) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        socket->setParent(nullptr);
        Client client;
        client.tailscale = tailscale;
        m_clients.insert(socket, client);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readFrom(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            const bool stream = m_clients.value(socket).stream;
            m_clients.remove(socket);
            socket->deleteLater();
            if (stream)
                emit devicesChanged();
        });
        // Una petición que no acaba de llegar no se queda colgada para siempre.
        QTimer::singleShot(30000, socket, [this, socket] {
            if (m_clients.contains(socket) && !m_clients.value(socket).stream && !m_clients.value(socket).waiting)
                socket->disconnectFromHost();
        });
    }
}

void RemoteServer::readFrom(QTcpSocket* socket) {
    auto it = m_clients.find(socket);
    if (it == m_clients.end() || it->stream)
        return;
    it->buffer += socket->readAll();
    HttpRequest request;
    // El cuerpo grande (un mensaje con fotos), solo con la clave de un aparato
    // emparejado: se decide con las cabeceras, antes de leerlo.
    const auto limit = [this](const HttpRequest& head) {
        return deviceOf(head).isEmpty() ? kMaxUnpairedBody : kMaxBody;
    };
    switch (parseHttpRequest(it->buffer, &request, limit)) {
    case HttpParse::NeedMore:
        return;
    case HttpParse::Bad:
        reply(socket, 400, "text/plain", "bad request");
        return;
    case HttpParse::TooLarge:
        reply(socket, 413, "text/plain", "too large");
        return;
    case HttpParse::Done:
        // Una por conexión: lo que venga detrás no se atiende.
        disconnect(socket, &QTcpSocket::readyRead, this, nullptr);
        route(socket, request);
        return;
    }
}

// El aparato emparejado que hace la petición, por su clave; vacío si no lo es.
QString RemoteServer::deviceOf(const HttpRequest& request) {
    if (m_account && !m_account->exists())
        return {};
    const QByteArray auth = request.header("authorization");
    return auth.startsWith("Bearer ") ? m_devices.check(QString::fromLatin1(auth.mid(7).trimmed())) : QString();
}

void RemoteServer::reply(QTcpSocket* socket, int status, const QByteArray& type, const QByteArray& body) {
    socket->write(httpResponse(status, type, body));
    socket->disconnectFromHost();
}

void RemoteServer::replyJson(QTcpSocket* socket, int status, const QJsonObject& body) {
    reply(socket, status, "application/json; charset=utf-8", QJsonDocument(body).toJson(QJsonDocument::Compact));
}

void RemoteServer::route(QTcpSocket* socket, const HttpRequest& request) {
    // Se llega por la dirección, no por un nombre (ver `isAddressHost`).
    if (!isAddressHost(request.header("host"))) {
        reply(socket, 403, "text/plain", "forbidden");
        return;
    }
    const QString& path = request.path;
    const bool get = request.method == "GET";
    const bool post = request.method == "POST";
    if (get && (path == QLatin1String("/") || path == QLatin1String("/index.html"))) {
        socket->write(httpResponse(200, "text/html; charset=utf-8", resource(QStringLiteral("phone.html")),
                                   {{"Content-Security-Policy",
                                     "default-src 'none'; script-src 'self'; style-src 'self'; "
                                     "img-src 'self' blob: data:; connect-src 'self'; manifest-src 'self'; "
                                     "base-uri 'none'; form-action 'none'; frame-ancestors 'none'"}}));
        socket->disconnectFromHost();
        return;
    }
    // Lo que carga la página: sus estilos y sus scripts, y nada más.
    if (get && path == QLatin1String("/phone.css")) {
        reply(socket, 200, "text/css; charset=utf-8", resource(QStringLiteral("phone.css")));
        return;
    }
    if (get && (path == QLatin1String("/phone.js") || path == QLatin1String("/phone-markdown.js") ||
                path == QLatin1String("/phone-text.js") || path == QLatin1String("/phone-agent.js"))) {
        reply(socket, 200, "text/javascript; charset=utf-8", resource(path.mid(1)));
        return;
    }
    if (get && path == QLatin1String("/manifest.webmanifest")) {
        reply(socket, 200, "application/manifest+json", resource(QStringLiteral("manifest.webmanifest")));
        return;
    }
    if (get && path == QLatin1String("/icon.png")) {
        reply(socket, 200, "image/png", resource(QStringLiteral("icon.png")));
        return;
    }
    if (get && path == QLatin1String("/api/account")) {
        replyJson(socket, 200, {{QStringLiteral("exists"), !m_account || m_account->exists()}});
        return;
    }
    if (post && path == QLatin1String("/api/pair")) {
        handlePair(socket, request);
        return;
    }
    if (!path.startsWith(QLatin1String("/api/"))) {
        reply(socket, 404, "text/plain", "not found");
        return;
    }
    // Todo lo demás, solo con la clave de un aparato emparejado.
    const QString device = deviceOf(request);
    if (device.isEmpty()) {
        replyJson(socket, 401, {{QStringLiteral("error"), QStringLiteral("unpaired")}});
        return;
    }
    m_clients[socket].device = device;
    if (get && path == QLatin1String("/api/events"))
        openStream(socket);
    else if (post && path == QLatin1String("/api/send"))
        handleSend(socket, request);
    else if (get && path == QLatin1String("/api/image"))
        handleImage(socket, request);
    else if (get && path == QLatin1String("/api/file"))
        handleFile(socket, request);
    else if (post && path == QLatin1String("/api/stop")) {
        m_chat->stop();
        replyJson(socket, 200, {{QStringLiteral("ok"), true}});
    } else if (post && routeOptions(socket, path, request)) {
    } else if (post && path == QLatin1String("/api/new")) {
        m_chat->newConversation();
        replyJson(socket, 200, {{QStringLiteral("ok"), true}});
    } else if (post && path == QLatin1String("/api/open")) {
        const qint64 id = qint64(QJsonDocument::fromJson(request.body).object().value(QLatin1String("id")).toDouble());
        m_chat->openConversation(id);
        replyJson(socket, 200, {{QStringLiteral("ok"), m_chat->currentConversation() == id}});
    } else {
        reply(socket, 404, "text/plain", "not found");
    }
}

}
