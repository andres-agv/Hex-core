// RemoteServer: la mesa de trabajo desde el móvil. Se ve la lista, se
// lee cada fichero, se sube uno del móvil (queda en el PC, junto a los demás)
// y se deshace un cambio del modelo. El resto del servidor, en
// remote_server.cpp y remote_api.cpp.
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpSocket>

#include "hexcore/chat_session.hpp"
#include "hexcore/desk.hpp"
#include "hexcore/file_preview.hpp"
#include "hexcore/message_model.hpp"
#include "hexcore/remote/remote_server.hpp"

namespace hexcore {

namespace {
// Lo que se sube de una vez: un capítulo o unas notas, no una biblioteca.
constexpr qsizetype kMaxUpload = 8 * 1024 * 1024;
}

void RemoteServer::watchDesk() {
    Desk* desk = m_chat->desk();
    const auto dirtyState = [this] {
        m_dirtyState = true;
        if (!m_flush.isActive())
            m_flush.start();
    };
    connect(desk, &QAbstractItemModel::dataChanged, this, dirtyState);
    connect(desk, &QAbstractItemModel::rowsInserted, this, dirtyState);
    connect(desk, &QAbstractItemModel::rowsRemoved, this, dirtyState);
    connect(desk, &QAbstractItemModel::modelReset, this, dirtyState);
}

QString RemoteServer::fileId(const QString& path) {
    return QString::fromLatin1(QCryptographicHash::hash(QDir::cleanPath(QDir::fromNativeSeparators(path)).toUtf8(),
                                                        QCryptographicHash::Sha1).toHex().left(16));
}

QJsonArray RemoteServer::deskJson() const {
    // Lo que se ve de cada fichero; el móvil pide luego cada uno por su
    // posición, nunca por su ruta. `changed` le dice cuándo volver a pedirlo.
    const Desk* desk = m_chat->desk();
    QJsonArray files;
    for (int row = 0; row < desk->rowCount(); ++row) {
        const QModelIndex at = desk->index(row);
        files.append(QJsonObject{
            {QStringLiteral("name"), at.data(Desk::NameRole).toString()},
            {QStringLiteral("path"), at.data(Desk::PathRole).toString()},
            {QStringLiteral("id"), fileId(at.data(Desk::PathRole).toString())},
            {QStringLiteral("extension"), at.data(Desk::ExtensionRole).toString()},
            {QStringLiteral("language"), FilePreview::language(at.data(Desk::PathRole).toString())},   // para sus colores
            {QStringLiteral("words"), at.data(Desk::WordsRole).toInt()},
            {QStringLiteral("editable"), at.data(Desk::EditableRole).toBool()},
            {QStringLiteral("changed"), at.data(Desk::ModifiedRole).toDateTime().toString(Qt::ISODateWithMs)}});
    }
    return files;
}

bool RemoteServer::routeDesk(QTcpSocket* socket, const QString& path, const HttpRequest& request) {
    Desk* desk = m_chat->desk();
    if (request.method == "GET" && path == QLatin1String("/api/desk")) {
        // Un fichero de la mesa, por su posición. El texto, ya leído como lo
        // lee el modelo (cualquier codificación, en UTF-8); un PDF, tal cual.
        const int row = request.query.queryItemValue(QStringLiteral("i")).toInt();
        const QStringList files = desk->files();
        if (row < 0 || row >= files.size()) {
            reply(socket, 404, "text/plain", "not found");
            return true;
        }
        const QString file = files.at(row);
        if (!desk->editable(file)) {
            sendFile(socket, file);
            return true;
        }
        QString text, why;
        if (!desk->read(file, &text, &why))
            reply(socket, 404, "text/plain", why.toUtf8());
        else
            reply(socket, 200, "text/plain; charset=utf-8", text.toUtf8());
        return true;
    }
    if (request.method == "POST" && path == QLatin1String("/api/desk/add")) {
        // Un fichero del móvil: el nombre, solo el nombre (sin carpeta), y el
        // contenido en base64.
        const QJsonObject o = QJsonDocument::fromJson(request.body).object();
        const QByteArray bytes = QByteArray::fromBase64(o.value(QLatin1String("data")).toString().toLatin1());
        QString added, why;
        if (bytes.isEmpty() || bytes.size() > kMaxUpload)
            replyJson(socket, 413, {{QStringLiteral("error"), QStringLiteral("size")}});
        else if (!desk->take(o.value(QLatin1String("name")).toString(), bytes, &added, &why))
            replyJson(socket, 400, {{QStringLiteral("error"), why}});
        else
            replyJson(socket, 200, {{QStringLiteral("ok"), true}, {QStringLiteral("name"), desk->label(added)}});
        return true;
    }
    if (request.method == "POST" && path == QLatin1String("/api/desk/undo")) {
        // Deshacer un cambio que se ve en la conversación: la ficha se busca
        // por el mensaje y su posición, y el fichero y la versión son los que
        // quedaron guardados con ella, nunca unos que traiga la petición.
        const QJsonObject o = QJsonDocument::fromJson(request.body).object();
        const QModelIndex index = m_chat->messages()->index(o.value(QLatin1String("row")).toInt());
        const QVariantMap card = index.isValid()
            ? index.data(MessageModel::CardsRole).toList().value(o.value(QLatin1String("card")).toInt()).toMap()
            : QVariantMap();
        const bool ok = card.value(QStringLiteral("kind")).toString() == QLatin1String("desk")
            && card.value(QStringLiteral("action")).toString() == QLatin1String("edit")
            && desk->restore(card.value(QStringLiteral("path")).toString(), card.value(QStringLiteral("version")).toString());
        replyJson(socket, ok ? 200 : 409, {{QStringLiteral("ok"), ok}});
        return true;
    }
    return false;
}

}
