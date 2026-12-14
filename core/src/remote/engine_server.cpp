#include "hexcore/remote/engine_server.hpp"
#include "hexcore/runtime_client.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkDatagram>
#include <QPointer>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>

#include "hexcore/remote/remote_network.hpp"

#ifdef Q_OS_LINUX
#include <csignal>
#include <sys/prctl.h>
#endif

namespace hexcore {

namespace {

// La primera línea de una conexión no pasa de aquí.
constexpr qsizetype kMaxHello = 16 * 1024;
// Conexiones abiertas a la vez, desde una dirección y entre todas: un equipo
// tiene la de su motor y, de paso, alguna consulta suelta.
constexpr int kMaxPerPeer = 8;
constexpr int kMaxLinks = 32;
// Lo que se espera a que un motor se cierre solo antes de terminarlo.
constexpr int kStopMs = 5000;

QByteArray line(const QJsonObject& object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}

}

EngineServer::EngineServer(QObject* parent) : QObject(parent) {
    connect(&m_devices, &RemoteDevices::changed, this, &EngineServer::devicesChanged);
    connect(&m_devices, &RemoteDevices::removed, this, &EngineServer::dropDevice);
}

EngineServer::~EngineServer() {
    close();
}

void EngineServer::setAccount(RemoteAccount* account) {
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

void EngineServer::openDevices(const QString& file) {
    m_devices.open(file);
}

void EngineServer::setEnabled(bool enabled) {
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    if (enabled)
        listen();
    else
        close();
    emit listeningChanged();
}

bool EngineServer::listening() const {
    return m_server && m_server->isListening();
}

int EngineServer::port() const {
    return listening() ? m_server->serverPort() : 0;
}

int EngineServer::discoveryPort() const {
    return m_discovery ? m_discovery->localPort() : 0;
}

QString EngineServer::name() const {
    return QHostInfo::localHostName();
}

QVariantList EngineServer::devices() const {
    QVariantList list;
    for (const RemoteDevices::Device& device : m_devices.devices())
        list.append(QVariantMap{{QStringLiteral("id"), device.id},
                                {QStringLiteral("name"), device.name},
                                {QStringLiteral("paired"), device.paired},
                                {QStringLiteral("lastSeen"), device.lastSeen}});
    return list;
}

QString EngineServer::lentTo() const {
    for (auto it = m_links.cbegin(); it != m_links.cend(); ++it) {
        if (!it->process)
            continue;
        for (const RemoteDevices::Device& device : m_devices.devices())
            if (device.id == it->device)
                return device.name;
    }
    return {};
}

void EngineServer::removeDevice(const QString& id) {
    m_devices.remove(id);
}

void EngineServer::listen() {
    close();
    m_error.clear();
    m_server = std::make_unique<QTcpServer>();
    connect(m_server.get(), &QTcpServer::pendingConnectionAvailable, this, &EngineServer::accept);
    if (!m_server->listen(QHostAddress::Any, quint16(m_port))) {
        m_error = m_server->errorString();
        qWarning().noquote() << "prestar el motor: no se pudo escuchar:" << m_error;
        m_server.reset();
        return;
    }
    m_discovery = std::make_unique<QUdpSocket>();
    if (m_discovery->bind(QHostAddress::AnyIPv4, quint16(m_discoveryPort),
                          QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint))
        connect(m_discovery.get(), &QUdpSocket::readyRead, this, &EngineServer::answerDiscovery);
    else
        qWarning().noquote() << "prestar el motor: sin búsqueda en la red:" << m_discovery->errorString();
}

void EngineServer::close() {
    const auto sockets = m_links.keys();
    for (QTcpSocket* socket : sockets)
        drop(socket);
    m_discovery.reset();
    m_server.reset();
    emit lendingChanged();
}

void EngineServer::accept() {
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        const QHostAddress peer = socket->peerAddress();
        const bool tailscale = isTailscalePeer(peer);
        if (!m_anyPeer && !tailscale && !isLanPeer(peer)) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        // Y con sitio: quien abre conexiones sin parar no se queda con todas.
        int fromPeer = 0;
        for (auto it = m_links.cbegin(); it != m_links.cend(); ++it)
            fromPeer += it.key()->peerAddress() == peer;
        if (fromPeer >= kMaxPerPeer || m_links.size() >= kMaxLinks) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        socket->setParent(nullptr);
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        Link link;
        link.tailscale = tailscale;
        m_links.insert(socket, link);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readFrom(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] { drop(socket); });
        // Quien conecta y no se presenta no se queda ocupando sitio.
        QTimer::singleShot(m_helloMs, socket, [this, socket] {
            const auto it = m_links.constFind(socket);
            if (it != m_links.cend() && !it->hello)
                drop(socket);
        });
    }
}

// Las preguntas de quién presta un motor, desde la red de casa.
void EngineServer::answerDiscovery() {
    while (m_discovery && m_discovery->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_discovery->receiveDatagram(2048);
        if (!m_anyPeer && !isLanPeer(datagram.senderAddress()))
            continue;
        const QJsonObject ask = QJsonDocument::fromJson(datagram.data()).object();
        if (ask.value(QStringLiteral("hex_engine_discover")).toInt() != 1)
            continue;
        // Con su huella y sus direcciones de casa: contesta por cada tarjeta
        // que reciba la pregunta (también las de WSL o Hyper-V), y quien busca
        // lo cuenta una vez y por la dirección buena.
        const QJsonObject reply{{QStringLiteral("hex_engine"), 1},
                                {QStringLiteral("id"), machineId()},
                                {QStringLiteral("addresses"), QJsonArray::fromStringList(lanAddresses())},
                                {QStringLiteral("name"), name()},
                                {QStringLiteral("port"), port()},
                                {QStringLiteral("account"), !m_account || m_account->exists()}};
        m_discovery->writeDatagram(QJsonDocument(reply).toJson(QJsonDocument::Compact), datagram.senderAddress(),
                                   quint16(datagram.senderPort()));
    }
}

void EngineServer::readFrom(QTcpSocket* socket) {
    auto it = m_links.find(socket);
    if (it == m_links.end())
        return;
    if (it->hello) {
        // Solo quien pidió el motor con su clave buena tiene algo más que
        // decir. Lo demás (emparejar, mientras se comprueba la contraseña;
        // preguntar por los modelos) no se guarda: se tira.
        if (!it->engine) {
            socket->readAll();
            return;
        }
        // Lo que llega es para el motor (guardado mientras se lanza).
        if (it->process)
            toEngine(socket, socket->readAll());
        else if (it->buffer.size() < 64 * 1024 * 1024)
            it->buffer += socket->readAll();
        else
            drop(socket);
        return;
    }
    it->buffer += socket->readAll();
    const qsizetype end = it->buffer.indexOf('\n');
    if (end < 0) {
        if (it->buffer.size() > kMaxHello)
            drop(socket);
        return;
    }
    const QByteArray first = it->buffer.left(end);
    const QByteArray rest = it->buffer.mid(end + 1);
    it->buffer.clear();
    it->hello = true;
    const QJsonObject hello = QJsonDocument::fromJson(first).object();
    if (hello.value(QStringLiteral("hex_engine")).toInt() != 1) {
        drop(socket);
        return;
    }
    handleHello(socket, hello);
    // Lo que el otro lado mandara ya detrás de su presentación se guarda para el motor.
    auto again = m_links.find(socket);
    if (again != m_links.end() && again->engine && !rest.isEmpty()) {
        if (again->process)
            toEngine(socket, rest);
        else
            again->buffer.prepend(rest);
    }
}

// Con la cuenta ya comprobada: el equipo queda emparejado y recibe su clave.
void EngineServer::joinDevice(QTcpSocket* socket, const QJsonObject& hello) {
    QString device = hello.value(QStringLiteral("device")).toString().trimmed().left(60);
    if (device.isEmpty())
        device = tr("Computer");
    const QString key = m_devices.join(device);
    replyAndClose(socket, {{QStringLiteral("key"), key},
                           {QStringLiteral("name"), name()},
                           {QStringLiteral("tailscale"), tailscaleAddresses().value(0)}});
}

void EngineServer::handleHello(QTcpSocket* socket, const QJsonObject& hello) {
    Link& link = m_links[socket];
    const QString op = hello.value(QStringLiteral("op")).toString();
    if (op == QLatin1String("pair")) {
        // Quien llega aquí es de casa o de Tailscale (`accept`). Ahora, la cuenta.
        const QString user = hello.value(QStringLiteral("user")).toString();
        const QString password = hello.value(QStringLiteral("password")).toString();
        if (m_account && !m_account->exists()) {
            if (!hello.value(QStringLiteral("create")).toBool())
                return refuse(socket, QStringLiteral("hex_setup"));
            if (link.tailscale)
                return refuse(socket, QStringLiteral("hex_setup_home"));
            const QString problem = RemoteAccount::problem(user, password);
            if (!problem.isEmpty())
                return refuse(socket, QStringLiteral("hex_bad_") + problem);
            m_account->create(user, password);
        } else if (m_account) {
            // Comprobar la contraseña tarda: fuera de este hilo, y se contesta
            // al volver si quien preguntó sigue ahí.
            const QPointer<QTcpSocket> asker(socket);
            m_account->checkAsync(user, password, socket->peerAddress().toString(), this,
                                  [this, asker, hello](RemoteAccount::Result result, int seconds) {
                if (!asker || !m_links.contains(asker))
                    return;
                if (result == RemoteAccount::Result::Wait)
                    refuse(asker, QStringLiteral("hex_wait"), QString::number(seconds));
                else if (result == RemoteAccount::Result::Wrong)
                    refuse(asker, QStringLiteral("hex_wrong_login"));
                else
                    joinDevice(asker, hello);
            });
            return;
        }
        return joinDevice(socket, hello);
    }
    link.device = m_devices.check(hello.value(QStringLiteral("key")).toString());
    if (link.device.isEmpty())
        return refuse(socket, QStringLiteral("hex_not_paired"));
    if (op == QLatin1String("models")) {
        QJsonArray models;
        for (const auto& [file, path] : offeredModels())
            models.append(QJsonObject{{QStringLiteral("file"), file},
                                      {QStringLiteral("kind"), m_kindOf ? m_kindOf(path) : QStringLiteral("text")},
                                      {QStringLiteral("size"), QFileInfo(path).size()}});
        return replyAndClose(socket, {{QStringLiteral("name"), name()},
                                      {QStringLiteral("id"), machineId()},
                                      {QStringLiteral("engine"), QFileInfo(m_runtime).isFile()},
                                      {QStringLiteral("models"), models}});
    }
    if (op == QLatin1String("engine")) {
        link.engine = true;
        return lend(socket, hello.value(QStringLiteral("model")).toString(), hello.value(QStringLiteral("ctx")).toString());
    }
    refuse(socket, QStringLiteral("hex_refused"));
}

void EngineServer::replyAndClose(QTcpSocket* socket, const QJsonObject& reply) {
    socket->write(line(reply));
    socket->disconnectFromHost();
}

void EngineServer::refuse(QTcpSocket* socket, const QString& code, const QString& message) {
    replyAndClose(socket, {{QStringLiteral("type"), QStringLiteral("error")},
                           {QStringLiteral("error"), code},
                           {QStringLiteral("code"), code},
                           {QStringLiteral("message"), message}});
}

QList<QPair<QString, QString>> EngineServer::offeredModels() const {
    QList<QPair<QString, QString>> out;
    if (!m_modelsFolder.isEmpty()) {
        const QFileInfoList files =
            QDir(m_modelsFolder).entryInfoList({QStringLiteral("*.hnf")}, QDir::Files, QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo& f : files)
            out.append({f.fileName(), f.absoluteFilePath()});
    }
    for (const QString& chosen : m_chosenModels) {
        const QFileInfo f(chosen);
        if (chosen.isEmpty() || !f.isFile() || !f.fileName().endsWith(QLatin1String(".hnf"), Qt::CaseInsensitive))
            continue;
        bool known = false;
        for (const auto& [name, where] : std::as_const(out))
            known = known || name == f.fileName();
        if (!known)
            out.append({f.fileName(), f.absoluteFilePath()});
    }
    return out;
}

void EngineServer::lend(QTcpSocket* socket, const QString& model, const QString& context) {
    // Solo un nombre de fichero de los que se ofrecen, nunca una ruta.
    const QString file = QFileInfo(model).fileName();
    QString path;
    if (!file.isEmpty() && file == model)
        for (const auto& [name, where] : offeredModels())
            if (name == file)
                path = where;
    if (path.isEmpty())
        return refuse(socket, QStringLiteral("hex_no_model"), file);
    if (m_runtime.isEmpty() || !QFileInfo(m_runtime).isFile())
        return refuse(socket, QStringLiteral("hex_no_engine"));
    bool number = false;
    const int tokens = context.toInt(&number);
    const QString ctx = number && tokens > 0 ? QString::number(tokens) : QStringLiteral("auto");
    // Un motor a la vez: el que estaba se queda sin él. También el de este
    // mismo equipo, si vuelve a pedirlo antes de que su conexión anterior
    // haya muerto (un corte de red, otro modelo): si no, dos motores se
    // repartirían la misma memoria de la gráfica. Sus consultas sueltas
    // (los modelos que hay) no se le cortan.
    const QString device = m_links.value(socket).device;
    const auto sockets = m_links.keys();
    for (QTcpSocket* other : sockets) {
        const Link link = m_links.value(other);
        if (other != socket && !link.device.isEmpty() && (link.device != device || link.engine))
            drop(other);
    }
    if (anyEngine() || !m_makeRoom) {
        launch(socket, path, ctx);
        return;
    }
    QPointer<QTcpSocket> alive(socket);
    m_makeRoom([this, alive, path, ctx] {
        if (alive && m_links.contains(alive.data()))
            launch(alive.data(), path, ctx);
    });
}

bool EngineServer::anyEngine() const {
    for (auto it = m_links.cbegin(); it != m_links.cend(); ++it)
        if (it->process)
            return true;
    return false;
}

void EngineServer::launch(QTcpSocket* socket, const QString& modelPath, const QString& context) {
    auto* process = new QProcess(this);
    m_links[socket].process = process;
    connect(process, &QProcess::readyReadStandardOutput, this, [this, socket] { relayOut(socket); });
    connect(process, &QProcess::readyReadStandardError, this, [this, socket] { relayErr(socket); });
    connect(process, &QProcess::finished, this, [this, socket, process] {
        auto it = m_links.find(socket);
        if (it != m_links.end() && it->process == process) {
            relayOut(socket);
            relayErr(socket);
            it->process = nullptr;
            socket->disconnectFromHost();
        }
        process->deleteLater();
        emit lendingChanged();
    });
    connect(process, &QProcess::errorOccurred, this, [this, socket, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        auto it = m_links.find(socket);
        if (it != m_links.end() && it->process == process) {
            it->process = nullptr;
            refuse(socket, QStringLiteral("hex_no_engine"), process->errorString());
        }
        process->deleteLater();
    });
    qInfo().noquote() << "prestar el motor:" << QFileInfo(modelPath).fileName() << "a" << lentTo();
    // Para cazar un fallo que solo sale con lo que manda el otro equipo: con
    // HEXCORE_ENGINE_TRACE=<carpeta>, cada uso deja ahí, tal cual, lo que llegó
    // para el motor (se puede volver a dar a `helios_runtime` por su entrada).
    if (const QString folder = qEnvironmentVariable("HEXCORE_ENGINE_TRACE"); !folder.isEmpty()) {
        QDir().mkpath(folder);
        m_links[socket].trace = QDir(folder).filePath(
            QStringLiteral("prestado-%1-%2.ndjson")
                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")), QFileInfo(modelPath).baseName()));
        qInfo().noquote() << "prestar el motor: traza en" << m_links[socket].trace;
    }
#ifdef Q_OS_LINUX
    // Que muera con este Hex: si se cierra de golpe, el motor no se queda
    // ocupando la tarjeta (pasó con uno prestado, 8,8 GB).
    process->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
#endif
    process->start(m_runtime, QStringList{QStringLiteral("--model"), modelPath, QStringLiteral("--ctx"), context}
                                  + m_extraArguments);
    // Lo que llegó pegado a la presentación.
    const QByteArray early = std::exchange(m_links[socket].buffer, {});
    if (!early.isEmpty())
        toEngine(socket, early);
    emit lendingChanged();
}

// Lo que dice el motor, a la conexión. Hasta `ready` se mira línea a línea
// (antes no hay bytes de imágenes); después pasa tal cual.
void EngineServer::relayOut(QTcpSocket* socket) {
    auto it = m_links.find(socket);
    if (it == m_links.end() || !it->process)
        return;
    const QByteArray data = it->process->readAllStandardOutput();
    if (it->ready) {
        socket->write(data);
        return;
    }
    it->out += data;
    qsizetype end;
    while (!it->ready && (end = it->out.indexOf('\n')) >= 0) {
        const QByteArray one = it->out.left(end + 1);
        it->out.remove(0, end + 1);
        socket->write(one);
        if (QJsonDocument::fromJson(one.trimmed()).object().value(QStringLiteral("type")).toString() == QLatin1String("ready"))
            it->ready = true;
    }
    if (it->ready && !it->out.isEmpty())
        socket->write(std::exchange(it->out, {}));
}

// Lo que dice por stderr: antes de estar listo va a la conexión (es lo que
// explica por qué no carga); después solo al registro de este equipo.
void EngineServer::relayErr(QTcpSocket* socket) {
    auto it = m_links.find(socket);
    if (it == m_links.end() || !it->process)
        return;
    it->err += it->process->readAllStandardError();
    qsizetype end;
    while ((end = it->err.indexOf('\n')) >= 0) {
        const QByteArray one = it->err.left(end).trimmed();
        it->err.remove(0, end + 1);
        if (one.isEmpty())
            continue;
        qInfo().noquote() << "motor prestado:" << QString::fromUtf8(one);
        if (!it->ready)
            socket->write(line({{QStringLiteral("type"), QStringLiteral("diagnostic")},
                                {QStringLiteral("line"), QString::fromUtf8(one)}}));
    }
}

// Se cortó la conexión: su motor se cierra (pidiéndolo y, si no, a la fuerza).
void EngineServer::toEngine(QTcpSocket* socket, const QByteArray& data) {
    const auto it = m_links.constFind(socket);
    if (it == m_links.cend() || !it->process || data.isEmpty())
        return;
    it->process->write(data);
    if (!it->trace.isEmpty()) {
        QFile trace(it->trace);
        if (trace.open(QIODevice::Append))
            trace.write(data);
    }
}

void EngineServer::drop(QTcpSocket* socket) {
    auto it = m_links.find(socket);
    if (it == m_links.end())
        return;
    QProcess* process = it->process;
    m_links.erase(it);
    socket->disconnect(this);
    socket->abort();
    socket->deleteLater();
    if (process) {
        process->disconnect(this);
        connect(process, &QProcess::finished, process, &QObject::deleteLater);
        process->write(kEngineBye);
        process->closeWriteChannel();
        QTimer::singleShot(kStopMs, process, [process] {
            if (process->state() != QProcess::NotRunning)
                process->kill();
        });
    }
    emit lendingChanged();
}

void EngineServer::dropDevice(const QString& id) {
    const auto sockets = m_links.keys();
    for (QTcpSocket* socket : sockets)
        if (m_links.value(socket).device == id)
            drop(socket);
}

}
