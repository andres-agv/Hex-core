// RemoteServer: el modo agente y los ajustes del día a día desde el móvil. El
// resto del servidor, en remote_server.cpp y remote_api.cpp.
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTcpSocket>

#include "hexcore/chat_session.hpp"
#include "hexcore/remote/remote_server.hpp"

namespace hexcore {

void RemoteServer::setOptions(OptionsGetter get, OptionSetter set) {
    m_getOptions = std::move(get);
    m_setOption = std::move(set);
    optionsChanged();
}

void RemoteServer::optionsChanged() {
    m_dirtyState = true;
    if (!m_flush.isActive())
        m_flush.start();
}

QJsonObject RemoteServer::agentJson() const {
    // El catálogo, con lo que el perfil del modelo cargado ofrece (lo que
    // cuelga de un tema vale si vale el tema), como en la ventana.
    const QVariant profileTools = m_chat->agentProfileMap().value(QStringLiteral("tools"));
    const QStringList offered = profileTools.toStringList();
    QJsonArray catalog;
    for (const QVariant& value : m_chat->agentCatalog()) {
        QVariantMap tool = value.toMap();
        const QString id = tool.value(QStringLiteral("id")).toString();
        const QString within = tool.value(QStringLiteral("within")).toString();
        tool.insert(QStringLiteral("offered"),
                    !profileTools.isValid() || offered.contains(id) || (!within.isEmpty() && offered.contains(within)));
        catalog.append(QJsonObject::fromVariantMap(tool));
    }
    QJsonObject out{{QStringLiteral("mode"), m_chat->mode()},
                    {QStringLiteral("catalog"), catalog},
                    {QStringLiteral("agentTools"), QJsonArray::fromStringList(m_chat->agentTools())},
                    {QStringLiteral("permission"), QJsonObject::fromVariantMap(m_chat->permission())},
                    {QStringLiteral("canThink"), m_chat->canThink()},
                    {QStringLiteral("thinking"), m_chat->thinkingLevel()}};
    if (m_getOptions)
        out.insert(QStringLiteral("options"), m_getOptions());
    return out;
}

bool RemoteServer::routeOptions(QTcpSocket* socket, const QString& path, const HttpRequest& request) {
    const QJsonObject o = QJsonDocument::fromJson(request.body).object();
    const bool busy = m_chat->busy();
    if (path == QLatin1String("/api/mode")) {
        const QString mode = o.value(QLatin1String("mode")).toString();
        if (mode != QLatin1String("chat") && mode != QLatin1String("agent")) {
            replyJson(socket, 400, {{QStringLiteral("error"), QStringLiteral("mode")}});
        } else if (busy && mode != m_chat->mode()) {
            replyJson(socket, 409, {{QStringLiteral("error"), QStringLiteral("busy")}});
        } else {
            m_chat->setMode(mode);
            replyJson(socket, 200, {{QStringLiteral("ok"), m_chat->mode() == mode}});
        }
        return true;
    }
    if (path == QLatin1String("/api/tools")) {
        // Solo ids del catálogo; lo demás se ignora.
        QSet<QString> known;
        for (const QVariant& tool : m_chat->agentCatalog())
            known.insert(tool.toMap().value(QStringLiteral("id")).toString());
        QStringList tools;
        for (const QJsonValue& value : o.value(QLatin1String("tools")).toArray())
            if (known.contains(value.toString()) && !tools.contains(value.toString()))
                tools.append(value.toString());
        m_chat->setAgentTools(tools);
        replyJson(socket, 200, {{QStringLiteral("ok"), true}});
        return true;
    }
    if (path == QLatin1String("/api/permission")) {
        // Solo si de verdad se espera un permiso, y ese: un toque tardío no
        // contesta al siguiente, aunque sea de la misma herramienta. `serial`
        // es el número de la pregunta que vio quien contesta.
        const QVariantMap asked = m_chat->permission();
        const QString tool = asked.value(QStringLiteral("tool")).toString();
        const QJsonValue serial = o.value(QLatin1String("serial"));
        if (tool.isEmpty() || tool != o.value(QLatin1String("tool")).toString() || !serial.isDouble() ||
            qint64(serial.toDouble()) != asked.value(QStringLiteral("serial")).toLongLong()) {
            replyJson(socket, 409, {{QStringLiteral("error"), QStringLiteral("none")}});
            return true;
        }
        m_chat->answerPermission(o.value(QLatin1String("allow")).toBool());
        replyJson(socket, 200, {{QStringLiteral("ok"), true}});
        return true;
    }
    if (path == QLatin1String("/api/option")) {
        const QString key = o.value(QLatin1String("key")).toString();
        const bool ok = m_setOption && m_setOption(key, o.value(QLatin1String("value")));
        if (ok)
            optionsChanged();
        replyJson(socket, ok ? 200 : 400, {{QStringLiteral("ok"), ok}});
        return true;
    }
    return false;
}

}
