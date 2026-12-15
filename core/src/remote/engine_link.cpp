#include "hexcore/remote/engine_link.hpp"

#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QPointer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QUrl>

#include "hexcore/remote/engine_cipher.hpp"
#include "hexcore/remote/engine_server.hpp"
#include "hexcore/remote/remote_network.hpp"
#include "hexcore/settings.hpp"

namespace hexcore {

namespace {

// Lo que se espera a que contesten a la búsqueda.
constexpr int kSearchMs = 1500;
// Lo que se espera a cada dirección, y a su respuesta.
constexpr int kConnectMs = 3000;
constexpr int kAnswerMs = 8000;
// Una respuesta (la más larga, la lista de modelos) no pasa de aquí.
constexpr qsizetype kMaxAnswer = 256 * 1024;

}

EngineLink::EngineLink(Settings* settings, QObject* parent) : QObject(parent), m_settings(settings) {
    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(kSearchMs);
    connect(&m_searchTimer, &QTimer::timeout, this, [this] {
        m_discovery.reset();
        emit serversChanged();
    });
    connect(m_settings, &Settings::remoteServerChanged, this, [this] {
        ++m_modelsTurn;
        m_models.clear();
        m_modelsState = QStringLiteral("idle");
        m_modelsError.clear();
        m_via.clear();
        emit modelsChanged();
    });
}

EngineLink::~EngineLink() = default;

void EngineLink::discover() {
    m_servers.clear();
    m_discovery = std::make_unique<QUdpSocket>();
    if (!m_discovery->bind(QHostAddress::AnyIPv4, 0)) {
        m_discovery.reset();
        emit serversChanged();
        return;
    }
    connect(m_discovery.get(), &QUdpSocket::readyRead, this, &EngineLink::readDiscovery);
    const QByteArray ask = R"({"hex_engine_discover":1})";
    if (!m_targets.isEmpty()) {
        for (const auto& target : m_targets)
            m_discovery->writeDatagram(ask, target.first, quint16(target.second));
    } else {
        // A toda la red de casa, por cada tarjeta de red que tenga una.
        m_discovery->writeDatagram(ask, QHostAddress::Broadcast, EngineServer::kDiscoveryPort);
        for (const QNetworkInterface& card : QNetworkInterface::allInterfaces()) {
            if (!(card.flags() & QNetworkInterface::IsUp) || !(card.flags() & QNetworkInterface::CanBroadcast))
                continue;
            for (const QNetworkAddressEntry& entry : card.addressEntries())
                if (!entry.broadcast().isNull() && isLanPeer(entry.ip()))
                    m_discovery->writeDatagram(ask, entry.broadcast(), EngineServer::kDiscoveryPort);
        }
    }
    m_searchTimer.start();
    emit serversChanged();
}

void EngineLink::readDiscovery() {
    while (m_discovery && m_discovery->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_discovery->receiveDatagram(4096);
        const QJsonObject reply = QJsonDocument::fromJson(datagram.data()).object();
        if (reply.value(QStringLiteral("hex_engine")).toInt() != 1)
            continue;
        // Este mismo equipo, si presta su motor: no se ofrece a sí mismo.
        const QString id = reply.value(QStringLiteral("id")).toString();
        if (!m_selfAllowed && !id.isEmpty() && id == machineId())
            continue;
        QHostAddress from = datagram.senderAddress();
        bool ok = false;
        const QHostAddress v4(from.toIPv4Address(&ok));
        if (ok)
            from = v4;
        // Si contestó por una tarjeta virtual (WSL, Hyper-V), su dirección de casa.
        QString address = from.toString();
        const QJsonArray homes = reply.value(QStringLiteral("addresses")).toArray();
        bool atHome = homes.isEmpty() || from.isLoopback();
        for (const QJsonValue& home : homes)
            atHome = atHome || home.toString() == address;
        if (!atHome)
            address = homes.first().toString();
        bool known = false;
        for (const QVariant& server : std::as_const(m_servers)) {
            const QVariantMap seen = server.toMap();
            known = known || seen.value(QStringLiteral("address")).toString() == address
                    || (!id.isEmpty() && seen.value(QStringLiteral("id")).toString() == id);
        }
        if (known)
            continue;
        m_servers.append(QVariantMap{{QStringLiteral("id"), id},
                                     {QStringLiteral("name"), reply.value(QStringLiteral("name")).toString()},
                                     {QStringLiteral("address"), address},
                                     {QStringLiteral("port"), reply.value(QStringLiteral("port")).toInt()},
                                     {QStringLiteral("account"), reply.value(QStringLiteral("account")).toBool(true)}});
        emit serversChanged();
    }
}

void EngineLink::ask(const QStringList& hosts, const QJsonObject& request, const QByteArray& serverKey,
                     Answer answer, bool another) {
    if (hosts.isEmpty()) {
        // Nadie; o solo contestó un equipo que no es el emparejado.
        answer(another ? QJsonObject{{QStringLiteral("code"), QStringLiteral("hex_identity")}} : QJsonObject(), {}, {});
        return;
    }
    const QString host = hosts.first();
    const QStringList rest = hosts.mid(1);
    const QUrl url(QStringLiteral("hex://") + host);
    auto* socket = new QTcpSocket(this);
    auto* timer = new QTimer(socket);
    timer->setSingleShot(true);
    auto buffer = std::make_shared<QByteArray>();
    auto done = std::make_shared<bool>(false);
    auto cipher = std::make_shared<EngineCipher>(EngineCipher::client(serverKey));
    QPointer<EngineLink> self(this);
    // Sin respuesta de esta dirección: la siguiente.
    auto next = [self, socket, done, rest, request, serverKey, answer, cipher, another] {
        if (*done)
            return;
        *done = true;
        socket->disconnect();
        socket->abort();
        socket->deleteLater();
        if (self)
            self->ask(rest, request, serverKey, answer, another || cipher->mismatch());
    };
    connect(timer, &QTimer::timeout, socket, next);
    connect(socket, &QTcpSocket::connected, socket, [socket, timer, request, cipher] {
        timer->start(kAnswerMs);
        // La pregunta sale, cifrada, en cuanto el otro equipo da sus claves.
        socket->write(cipher->greeting());
        cipher->seal(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    });
    connect(socket, &QTcpSocket::readyRead, socket, [socket, buffer, done, host, answer, cipher, next] {
        if (*done)
            return;
        QByteArray reply;
        if (!cipher->feed(socket->readAll(), buffer.get(), &reply)) {
            // No descifra, o no es el equipo emparejado.
            next();
            return;
        }
        if (!reply.isEmpty())
            socket->write(reply);
        const qsizetype end = buffer->indexOf('\n');
        if (end < 0) {
            // Quien manda y manda sin acabar la línea no se queda con la memoria.
            if (buffer->size() > kMaxAnswer)
                next();
            return;
        }
        *done = true;
        const QJsonObject got = QJsonDocument::fromJson(buffer->left(end)).object();
        socket->disconnect();
        socket->disconnectFromHost();
        socket->deleteLater();
        answer(got, host, cipher->serverKey());
    });
    connect(socket, &QTcpSocket::errorOccurred, socket, next);
    timer->start(kConnectMs);
    socket->connectToHost(url.host(), quint16(url.port(EngineServer::kPort)));
}

void EngineLink::pair(const QString& address, int port, const QString& user, const QString& password,
                      bool create) {
    if (m_pairing)
        return;
    m_pairing = true;
    m_pairError.clear();
    emit pairingChanged();
    const QString host = (address.contains(QLatin1Char(':')) ? QLatin1Char('[') + address + QLatin1Char(']') : address)
                         + QLatin1Char(':') + QString::number(port > 0 ? port : EngineServer::kPort);
    ask({host},
        {{QStringLiteral("hex_engine"), 1}, {QStringLiteral("op"), QStringLiteral("pair")},
         {QStringLiteral("device"), QHostInfo::localHostName()},
         {QStringLiteral("user"), user},
         {QStringLiteral("password"), password},
         {QStringLiteral("create"), create}},
        // Aún no se sabe qué clave tiene ese equipo: vale la que dé, y se guarda.
        {},
        [this, address, port](const QJsonObject& reply, const QString&, const QByteArray& serverKey) {
            m_pairing = false;
            const QString key = reply.value(QStringLiteral("key")).toString();
            if (key.isEmpty()) {
                m_pairError = describe(reply.isEmpty() ? QStringLiteral("hex_unreachable")
                                                       : reply.value(QStringLiteral("code")).toString(),
                                       reply.value(QStringLiteral("message")).toString());
                emit pairingChanged();
                return;
            }
            const QString name = reply.value(QStringLiteral("name")).toString();
            m_settings->setRemoteServer(name, address, reply.value(QStringLiteral("tailscale")).toString(), port, key,
                                        serverKey);
            emit pairingChanged();
            emit paired(name);
            refreshModels();
        });
}

void EngineLink::refreshModels() {
    if (!m_settings->remotePaired())
        return;
    m_modelsState = QStringLiteral("loading");
    m_modelsError.clear();
    emit modelsChanged();
    const QStringList hosts = m_settings->remoteHosts();
    const int turn = ++m_modelsTurn;
    ask(hosts,
        {{QStringLiteral("hex_engine"), 1}, {QStringLiteral("op"), QStringLiteral("models")},
         {QStringLiteral("key"), m_settings->remoteKey()}},
        m_settings->remoteServerKey(),
        [this, hosts, turn](const QJsonObject& reply, const QString& host, const QByteArray&) {
            if (turn != m_modelsTurn)
                return;
            if (reply.isEmpty() || reply.contains(QStringLiteral("code"))) {
                m_modelsState = QStringLiteral("error");
                m_modelsError = describe(reply.isEmpty() ? QStringLiteral("hex_unreachable")
                                                         : reply.value(QStringLiteral("code")).toString());
                m_via.clear();
                emit modelsChanged();
                return;
            }
            // Emparejado consigo mismo (pasaba cuando la búsqueda lo ofrecía):
            // sus modelos son los de aquí, y se dice en vez de enseñarlos.
            if (!m_selfAllowed && reply.value(QStringLiteral("id")).toString() == machineId()) {
                m_models.clear();
                m_modelsState = QStringLiteral("error");
                m_modelsError = tr("That is this same computer. Forget it and pair with the computer that has the graphics card.");
                m_via.clear();
                emit modelsChanged();
                return;
            }
            m_models = reply.value(QStringLiteral("models")).toArray().toVariantList();
            m_hasEngine = reply.value(QStringLiteral("engine")).toBool();
            m_modelsState = QStringLiteral("ok");
            const QUrl url(QStringLiteral("hex://") + host);
            m_via = isTailscalePeer(QHostAddress(url.host())) ? QStringLiteral("tailscale") : QStringLiteral("lan");
            emit modelsChanged();
        });
}

QString EngineLink::describe(const QString& code, const QString& message) const {
    if (code == QLatin1String("hex_setup"))
        return tr("That computer has no account yet: create it.");
    if (code == QLatin1String("hex_setup_home"))
        return tr("The account is created from the home network. Through Tailscale you can only sign in with one that already exists.");
    if (code == QLatin1String("hex_bad_user"))
        return tr("Choose a user name (up to 40 characters).");
    if (code == QLatin1String("hex_bad_password"))
        return tr("The password needs at least 10 characters.");
    if (code == QLatin1String("hex_wrong_login"))
        return tr("Wrong user or password.");
    if (code == QLatin1String("hex_wait"))
        return tr("Too many tries. Wait %1 s and try again.").arg(message.toInt() > 0 ? message.toInt() : 5);
    if (code == QLatin1String("hex_owned"))
        return tr("That computer is already paired with another one. On it, open Settings › External access and allow "
                  "pairing another computer.");
    if (code == QLatin1String("hex_lan_only"))
        return tr("Pairing is only possible from the home network.");
    if (code == QLatin1String("hex_not_paired"))
        return tr("That computer does not know this one any more: pair them again.");
    if (code == QLatin1String("hex_identity"))
        return tr("The computer that answered is not the one this was paired with. If Hex was reinstalled there, "
                  "forget it and pair them again.");
    if (code == QLatin1String("hex_unreachable"))
        return tr("No answer. Check that the other computer is on, lends its engine and is on this network.");
    return tr("The other computer refused (%1).").arg(code);
}

}
