// RemoteServer: los observadores desde el móvil. Se ven, con el final de lo que
// escriben, y se paran, se reactivan o se borran, siempre por su número. Crear
// uno es cosa del agente, con su permiso. El resto del servidor, en
// remote_server.cpp y remote_api.cpp.
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpSocket>

#include "hexcore/notices.hpp"
#include "hexcore/remote/remote_server.hpp"
#include "hexcore/watchers.hpp"

namespace hexcore {

void RemoteServer::setWatchers(Watchers* watchers) {
    if (m_watchers)
        disconnect(m_watchers, nullptr, this, nullptr);
    m_watchers = watchers;
    if (watchers)
        connect(watchers, &Watchers::changed, this, &RemoteServer::optionsChanged);
    optionsChanged();
}

void RemoteServer::notify(const Notice& notice) {
    broadcast("notice", {{QStringLiteral("kind"), notice.kind},
                         {QStringLiteral("title"), notice.title},
                         {QStringLiteral("text"), notice.text},
                         {QStringLiteral("conversation"), double(notice.conversation)}});
}

QJsonObject RemoteServer::watchersJson() const {
    const auto listed = [](const QVariantList& all) {
        QJsonArray out;
        for (const QVariant& value : all) {
            QJsonObject one = QJsonObject::fromVariantMap(value.toMap());
            // Dónde está su salida en el PC no le hace falta al móvil: la pide aquí.
            one.remove(QStringLiteral("log"));
            out.append(one);
        }
        return out;
    };
    if (!m_watchers)
        return {};
    return {{QStringLiteral("active"), listed(m_watchers->activeList())},
            {QStringLiteral("inactive"), listed(m_watchers->inactiveList())}};
}

bool RemoteServer::routeWatchers(QTcpSocket* socket, const QString& path, const HttpRequest& request) {
    if (path != QLatin1String("/api/watcher"))
        return false;
    if (request.method == "GET") {
        const qint64 id = request.query.queryItemValue(QStringLiteral("id")).toLongLong();
        if (!m_watchers || !m_watchers->find(id))
            reply(socket, 404, "text/plain", "not found");
        else
            reply(socket, 200, "text/plain; charset=utf-8", m_watchers->output(id, 20000).toUtf8());
        return true;
    }
    if (request.method != "POST")
        return false;
    const QJsonObject o = QJsonDocument::fromJson(request.body).object();
    const double id = o.value(QLatin1String("id")).toDouble();
    const QString action = o.value(QLatin1String("action")).toString();
    const bool ok = m_watchers && (action == QLatin1String("stop")     ? m_watchers->stopByPerson(id)
                                   : action == QLatin1String("resume") ? m_watchers->resumeByPerson(id)
                                   : action == QLatin1String("delete") ? m_watchers->removeByPerson(id)
                                                                       : false);
    replyJson(socket, ok ? 200 : 409, {{QStringLiteral("ok"), ok}});
    return true;
}

}
