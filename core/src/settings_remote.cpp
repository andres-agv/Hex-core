// Los ajustes del motor de otro equipo: si se usa, con qué equipo está
// emparejado este, qué modelos se le piden, y si este presta el suyo.

#include "hexcore/settings.hpp"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

#include "hexcore/remote/engine_server.hpp"
#include "hexcore/runtime_client.hpp"

namespace hexcore {

namespace {
const QLatin1String kUse("engine/remote");
const QLatin1String kName("engine/remote_name");
const QLatin1String kLan("engine/remote_lan");
const QLatin1String kTailscale("engine/remote_tailscale");
const QLatin1String kPort("engine/remote_port");
const QLatin1String kModel("engine/remote_model");
const QLatin1String kImageModel("engine/remote_image_model");
const QLatin1String kLend("remote/lend_engine");
const QLatin1String kKey("key");
const QLatin1String kServerKey("server_key");

// Solo un nombre de fichero: los modelos del otro equipo se piden así.
QString fileOnly(const QString& file) {
    const QString name = QFileInfo(file.trimmed()).fileName();
    return name == file.trimmed() ? name : QString();
}
}

void Settings::openRemote() {
    m_remote = {};
    m_remote.use = m_file->value(kUse, false).toBool();
    m_remote.name = m_file->value(kName).toString();
    m_remote.lan = m_file->value(kLan).toString();
    m_remote.tailscale = m_file->value(kTailscale).toString();
    m_remote.port = m_file->value(kPort, EngineServer::kPort).toInt();
    m_remote.model = fileOnly(m_file->value(kModel).toString());
    m_remote.imageModel = fileOnly(m_file->value(kImageModel).toString());
    m_lendEngine = m_file->value(kLend, false).toBool();
    if (!m_folder.isEmpty()) {
        const QSettings keys(QDir(m_folder).filePath(QStringLiteral("engine-link.ini")), QSettings::IniFormat);
        m_remote.key = keys.value(kKey).toString();
        m_remote.serverKey = QByteArray::fromBase64(keys.value(kServerKey).toString().toLatin1());
    }
    RuntimeClient::setRemoteKey(m_remote.key);
    RuntimeClient::setRemoteServerKey(m_remote.serverKey);
}

void Settings::storeRemote() {
    store(kUse, m_remote.use);
    store(kName, m_remote.name);
    store(kLan, m_remote.lan);
    store(kTailscale, m_remote.tailscale);
    store(kPort, m_remote.port);
    store(kModel, m_remote.model);
    store(kImageModel, m_remote.imageModel);
    if (!m_folder.isEmpty()) {
        QSettings keys(QDir(m_folder).filePath(QStringLiteral("engine-link.ini")), QSettings::IniFormat);
        if (m_remote.key.isEmpty())
            keys.remove(kKey);
        else
            keys.setValue(kKey, m_remote.key);
        if (m_remote.serverKey.isEmpty())
            keys.remove(kServerKey);
        else
            keys.setValue(kServerKey, QString::fromLatin1(m_remote.serverKey.toBase64()));
    }
    RuntimeClient::setRemoteKey(m_remote.key);
    RuntimeClient::setRemoteServerKey(m_remote.serverKey);
}

QStringList Settings::remoteHosts() const {
    const int port = m_remote.port > 0 ? m_remote.port : EngineServer::kPort;
    QStringList hosts;
    for (const QString& address : {m_remote.lan, m_remote.tailscale})
        if (!address.isEmpty())
            hosts.append((address.contains(QLatin1Char(':')) ? QLatin1Char('[') + address + QLatin1Char(']') : address)
                         + QLatin1Char(':') + QString::number(port));
    return hosts;
}

QString Settings::activeRuntime() const {
    return m_remote.use ? RuntimeClient::remoteAddress(remoteHosts()) : m_runtime;
}

bool Settings::activeConfigured() const {
    return m_remote.use ? remotePaired() && !m_remote.model.isEmpty() && !remoteHosts().isEmpty() : configured();
}

void Settings::setRemoteEngine(bool use) {
    if (use == m_remote.use)
        return;
    m_remote.use = use;
    storeRemote();
    emit engineChanged();
    emit imageModelChanged();
}

void Settings::setRemoteServer(const QString& name, const QString& lanAddress, const QString& tailscaleAddress,
                               int port, const QString& key, const QByteArray& serverKey) {
    m_remote.name = name.trimmed();
    m_remote.lan = lanAddress.trimmed();
    m_remote.tailscale = tailscaleAddress.trimmed();
    m_remote.port = port > 0 ? port : EngineServer::kPort;
    m_remote.key = key;
    m_remote.serverKey = serverKey;
    // Los modelos eran del equipo anterior.
    m_remote.model.clear();
    m_remote.imageModel.clear();
    storeRemote();
    emit remoteServerChanged();
    if (m_remote.use) {
        emit engineChanged();
        emit imageModelChanged();
    }
}

void Settings::setRemoteTailscale(const QString& address) {
    if (address.trimmed() == m_remote.tailscale || address.trimmed().isEmpty())
        return;
    m_remote.tailscale = address.trimmed();
    storeRemote();
    emit remoteServerChanged();
}

void Settings::forgetRemoteServer() {
    const bool was = m_remote.use;
    m_remote = {};
    storeRemote();
    emit remoteServerChanged();
    if (was) {
        emit engineChanged();
        emit imageModelChanged();
    }
}

void Settings::setRemoteModel(const QString& file) {
    const QString name = fileOnly(file);
    if (name == m_remote.model)
        return;
    m_remote.model = name;
    storeRemote();
    if (m_remote.use)
        emit engineChanged();
}

void Settings::setRemoteImageModel(const QString& file) {
    const QString name = fileOnly(file);
    if (name == m_remote.imageModel)
        return;
    m_remote.imageModel = name;
    storeRemote();
    if (m_remote.use)
        emit imageModelChanged();
}

void Settings::setLendEngine(bool lend) {
    if (lend == m_lendEngine)
        return;
    m_lendEngine = lend;
    store(kLend, lend);
    emit lendEngineChanged();
}

}
