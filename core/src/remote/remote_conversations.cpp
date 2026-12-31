// RemoteServer: las conversaciones guardadas desde el móvil. Se listan y se
// anclan, se renombran o se eliminan por su número, con las mismas reglas que en
// la barra lateral de la ventana. El resto del servidor, en remote_server.cpp.
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpSocket>

#include "hexcore/chat_session.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/remote/remote_server.hpp"

namespace hexcore {

namespace {
constexpr int kMaxConversations = 200;
}

QJsonObject RemoteServer::conversationsJson() const {
    QJsonArray list;
    if (m_store && m_store->isOpen()) {
        // Las del modo que hay en pantalla en el PC, como su barra lateral.
        const QList<ConversationSummary> all = m_store->conversations(m_chat->mode());
        for (qsizetype i = 0; i < all.size() && i < kMaxConversations; ++i)
            list.append(QJsonObject{{QStringLiteral("id"), double(all.at(i).id)},
                                    {QStringLiteral("title"), all.at(i).title},
                                    {QStringLiteral("updated"), all.at(i).updatedAt.toUTC().toString(Qt::ISODate)},
                                    {QStringLiteral("pinned"), all.at(i).pinned}});
    }
    return {{QStringLiteral("current"), double(m_chat->currentConversation())}, {QStringLiteral("list"), list}};
}

bool RemoteServer::routeConversation(QTcpSocket* socket, const QString& path, const HttpRequest& request) {
    if (request.method != "POST" || path != QLatin1String("/api/conversation"))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(request.body).object();
    const qint64 id = qint64(o.value(QLatin1String("id")).toDouble());
    const QString action = o.value(QLatin1String("action")).toString();
    // Solo las del modo en curso, que son las que se ven aquí y en el PC.
    const auto listed = [&] {
        const ConversationSummary one = m_store->conversation(id);
        return id > 0 && one.id == id && one.mode == m_chat->mode();
    };
    bool ok = m_store && m_store->isOpen() && listed();
    if (!ok) {
        replyJson(socket, 404, {{QStringLiteral("ok"), false}});
        return true;
    }
    if (action == QLatin1String("pin") || action == QLatin1String("unpin")) {
        ok = m_chat->pinConversation(id, action == QLatin1String("pin"));
    } else if (action == QLatin1String("rename")) {
        ok = m_chat->renameConversation(id, o.value(QLatin1String("title")).toString());
    } else if (action == QLatin1String("delete")) {
        // La de la pantalla no se borra a media respuesta: sigue ahí, y se dice.
        m_chat->deleteConversation(id);
        ok = !listed();
    } else {
        ok = false;
    }
    replyJson(socket, ok ? 200 : 409, {{QStringLiteral("ok"), ok}});
    return true;
}

}
