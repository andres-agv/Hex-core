// RemoteServer: lo que se le cuenta al móvil de la conversación y lo que pide.
#include "hexcore/remote/remote_server.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <algorithm>
#include <utility>

#include "hexcore/chat_session.hpp"
#include "hexcore/document.hpp"
#include "hexcore/file_preview.hpp"
#include "hexcore/message_model.hpp"

namespace hexcore {

namespace {

// Lo más que se aceptan de fotos en un mensaje.
constexpr int kMaxImages = 6;
// Ficheros (PDF, texto) por mensaje desde el móvil, y cuánto pesa cada uno.
constexpr int kMaxDocuments = 4;
constexpr qsizetype kMaxDocumentBytes = 8 * 1024 * 1024;

// El nombre de un fichero subido, sin nada que lo saque de su carpeta: es lo
// que se enseña con el mensaje y con lo que se guarda en la carpeta temporal.
QString uploadName(const QString& given) {
    QString name = given.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1);
    for (QChar& c : name)
        if (c.unicode() < 0x20 || QStringLiteral("<>:\"|?*").contains(c))
            c = QLatin1Char('_');
    name = name.trimmed().left(120);
    while (name.startsWith(QLatin1Char('.')))
        name.remove(0, 1);
    return name.isEmpty() ? QStringLiteral("document.txt") : name;
}
// Cuánto se espera a que este equipo baje un archivo de la red para el móvil.
constexpr int kDownloadWaitMs = 120000;

QString stateName(ChatSession::State state) {
    switch (state) {
    case ChatSession::State::Idle: return QStringLiteral("idle");
    case ChatSession::State::Loading: return QStringLiteral("loading");
    case ChatSession::State::Ready: return QStringLiteral("ready");
    case ChatSession::State::Generating: return QStringLiteral("generating");
    case ChatSession::State::Failed: return QStringLiteral("failed");
    }
    return {};
}

// `origin` (la cabecera Origin de un navegador) es la página servida desde
// `host`. Sin ella no es un navegador mandando desde otra página: vale.
bool ownOrigin(const QByteArray& origin, const QByteArray& host) {
    if (origin.isEmpty())
        return true;
    QByteArray from = origin.trimmed().toLower();
    if (from.startsWith("http://"))
        from.remove(0, 7);
    else if (from.startsWith("https://"))
        from.remove(0, 8);
    else
        return false;   // «null», una extensión, un fichero
    return !host.isEmpty() && from == host.trimmed().toLower();
}

// Lo que ha cambiado de un mensaje: `set`, los campos que son otros; `grow`, un texto
// que sigue (se conserva hasta `from` y detrás va `add`). Vacío si es el mismo.
QJsonObject messageChange(const QJsonObject& before, const QJsonObject& now) {
    QJsonObject set, grow;
    for (auto it = now.begin(); it != now.end(); ++it) {
        const QJsonValue had = before.value(it.key());
        if (had == it.value())
            continue;
        if (it.key() != QLatin1String("text") && it.key() != QLatin1String("thinking")) {
            set.insert(it.key(), it.value());
            continue;
        }
        const QString a = had.toString(), b = it.value().toString();
        qsizetype from = std::mismatch(a.cbegin(), a.cend(), b.cbegin(), b.cend()).first - a.cbegin();
        if (from > 0 && a.at(from - 1).isHighSurrogate())   // sin partir un emoji
            --from;
        grow.insert(it.key(), QJsonObject{{QStringLiteral("from"), from}, {QStringLiteral("add"), b.mid(from)}});
    }
    QJsonObject change;
    if (!set.isEmpty())
        change.insert(QStringLiteral("set"), set);
    if (!grow.isEmpty())
        change.insert(QStringLiteral("grow"), grow);
    return change;
}

QByteArray imageType(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("png"))
        return "image/png";
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg"))
        return "image/jpeg";
    if (suffix == QLatin1String("gif"))
        return "image/gif";
    if (suffix == QLatin1String("bmp"))
        return "image/bmp";
    if (suffix == QLatin1String("webp"))
        return "image/webp";
    return {};
}

}

void RemoteServer::watchChat() {
    MessageModel* model = m_chat->messages();
    const auto dirtyRow = [this](int first, int last) {
        for (int row = first; row <= last; ++row)
            m_dirtyRows.insert(row);
        if (!m_flush.isActive())   // sin reiniciarlo: con el modelo escribiendo, no vencería nunca
            m_flush.start();
    };
    const auto dirtyAll = [this] {
        m_dirtyAll = true;
        if (!m_flush.isActive())   // sin reiniciarlo: con el modelo escribiendo, no vencería nunca
            m_flush.start();
    };
    connect(model, &QAbstractItemModel::dataChanged, this,
            [dirtyRow](const QModelIndex& a, const QModelIndex& b) { dirtyRow(a.row(), b.row()); });
    connect(model, &QAbstractItemModel::rowsInserted, this,
            [dirtyRow](const QModelIndex&, int first, int last) { dirtyRow(first, last); });
    connect(model, &QAbstractItemModel::rowsRemoved, this, dirtyAll);
    connect(model, &QAbstractItemModel::modelReset, this, dirtyAll);
    const auto dirtyState = [this] {
        m_dirtyState = true;
        if (!m_flush.isActive())   // sin reiniciarlo: con el modelo escribiendo, no vencería nunca
            m_flush.start();
    };
    connect(m_chat, &ChatSession::stateChanged, this, dirtyState);
    connect(m_chat, &ChatSession::waitingChanged, this, dirtyState);
    connect(m_chat, &ChatSession::modelChanged, this, dirtyState);
    connect(m_chat, &ChatSession::asleepChanged, this, dirtyState);
    connect(m_chat, &ChatSession::asideChanged, this, dirtyState);
    connect(m_chat, &ChatSession::imageWorkingChanged, this, dirtyState);
    connect(m_chat, &ChatSession::statsChanged, this, dirtyState);
    connect(m_chat, &ChatSession::modeChanged, this, dirtyState);
    connect(m_chat, &ChatSession::agentToolsChanged, this, dirtyState);
    connect(m_chat, &ChatSession::permissionChanged, this, dirtyState);
    connect(m_chat, &ChatSession::thinkingLevelChanged, this, dirtyState);
    connect(m_chat, &ChatSession::agentProfileChanged, this, dirtyState);
    const auto dirtyConversations = [this] {
        m_dirtyConversations = true;
        if (!m_flush.isActive())   // sin reiniciarlo: con el modelo escribiendo, no vencería nunca
            m_flush.start();
    };
    connect(m_chat, &ChatSession::conversationChanged, this, dirtyConversations);
    connect(m_chat->conversations(), &QAbstractItemModel::modelReset, this, dirtyConversations);
    watchDesk();
}

void RemoteServer::flush() {
    bool anyStream = false;
    for (const Client& c : std::as_const(m_clients))
        anyStream = anyStream || c.stream;
    if (anyStream) {
        if (m_dirtyState)
            broadcast("state", stateJson());
        if (m_dirtyConversations)
            broadcast("conversations", conversationsJson());
        if (m_dirtyAll) {
            const QJsonArray all = messagesJson();
            broadcast("messages", {{QStringLiteral("messages"), all}});
            m_sent.clear();
            for (const QJsonValue& one : all)
                m_sent.append(one.toObject());
        } else {
            QList<int> rows(m_dirtyRows.cbegin(), m_dirtyRows.cend());
            std::sort(rows.begin(), rows.end());
            for (int row : rows)
                if (row < m_chat->messages()->rowCount())
                    sendRow(row);
        }
    }
    m_dirtyRows.clear();
    m_dirtyAll = m_dirtyState = m_dirtyConversations = false;
}

// Un mensaje que ha cambiado, a cada móvil. Mientras el modelo escribe esto pasa
// veinte veces por segundo: con el mensaje entero, una tarea del agente con sus
// comandos y lo que escribieron eran megas por segundo, y con poca cobertura el móvil
// se atrasaba hasta que se le cortaba (2026-12-31). Va solo lo que cambia.
void RemoteServer::sendRow(int row) {
    const QJsonObject now = messageJson(row);
    while (m_sent.size() <= row)
        m_sent.append(QJsonObject());
    const QJsonObject before = std::exchange(m_sent[row], now);
    const auto event = [row](const char* name, QJsonObject data) {
        data.insert(QStringLiteral("index"), row);
        return httpEvent(name, QJsonDocument(data).toJson(QJsonDocument::Compact));
    };
    const bool whole = std::any_of(m_clients.cbegin(), m_clients.cend(),
                                   [](const Client& c) { return c.stream && !c.patches; });
    if (before.isEmpty()) {
        toStreams(event("message", {{QStringLiteral("message"), now}}));
        return;
    }
    const QJsonObject change = messageChange(before, now);
    // Vacío y no nulo: a quien entiende los cambios no le llega nada si no hay ninguno.
    toStreams(whole ? event("message", {{QStringLiteral("message"), now}}) : QByteArray(),
              change.isEmpty() ? QByteArray("") : event("patch", change));
}

void RemoteServer::broadcast(const QByteArray& name, const QJsonObject& data) {
    toStreams(httpEvent(name, QJsonDocument(data).toJson(QJsonDocument::Compact)));
}

void RemoteServer::openStream(QTcpSocket* socket, bool patches) {
    // Lo pendiente sale antes para los demás: así todos parten de lo mismo que este.
    flush();
    m_clients[socket].stream = true;
    m_clients[socket].patches = patches;
    // Cada evento sale en el acto, sin esperar a juntarse con otros.
    socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    socket->write(httpEventStreamHead());
    QJsonObject snapshot = stateJson();
    const QJsonArray all = messagesJson();
    m_sent.clear();
    for (const QJsonValue& one : all)
        m_sent.append(one.toObject());
    snapshot.insert(QStringLiteral("messages"), all);
    snapshot.insert(QStringLiteral("conversations"), conversationsJson());
    socket->write(httpEvent("snapshot", QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
    emit devicesChanged();
}

QJsonObject RemoteServer::stateJson() const {
    QString language = m_language;
    if (language.isEmpty())
        language = QLocale().name().left(2);
    QJsonObject state = agentJson();
    const QJsonObject base{{QStringLiteral("state"), stateName(m_chat->state())},
            {QStringLiteral("error"), m_chat->error()},
            {QStringLiteral("asleep"), m_chat->asleep()},
            {QStringLiteral("waiting"), m_chat->waiting()},
            {QStringLiteral("aside"), m_chat->aside()},
            {QStringLiteral("model"), QFileInfo(m_chat->modelPath()).completeBaseName()},
            {QStringLiteral("vision"), m_chat->vision()},
            {QStringLiteral("imageWorking"), m_chat->imageWorking()},
            {QStringLiteral("contextUsed"), m_chat->contextUsed()},
            {QStringLiteral("contextLength"), m_chat->contextLength()},
            {QStringLiteral("compactions"), m_chat->compactions()},
            {QStringLiteral("tokensPerSecond"), m_chat->tokensPerSecond()},
            {QStringLiteral("desk"), deskJson()},
            {QStringLiteral("deskUnseen"), !m_chat->seesDesk()},   // el modelo no puede con ella
            {QStringLiteral("watchers"), watchersJson()},
            {QStringLiteral("lang"), language}};
    for (auto it = base.begin(); it != base.end(); ++it)
        state.insert(it.key(), it.value());
    return state;
}

QJsonObject RemoteServer::messageJson(int row) const {
    const QModelIndex index = m_chat->messages()->index(row);
    const auto value = [&index](int role) { return index.data(role); };
    QJsonArray documents;
    for (const QVariant& d : value(MessageModel::DocumentsRole).toList())
        documents.append(d.toMap().value(QStringLiteral("name")).toString());
    QJsonArray sources;
    for (const QVariant& s : value(MessageModel::SourcesRole).toList()) {
        const QVariantMap m = s.toMap();
        // Solo direcciones de la red: lo demás (una base tocada a mano) no sale como enlace.
        const QUrl url(m.value(QStringLiteral("url")).toString());
        if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
            continue;
        sources.append(QJsonObject{{QStringLiteral("title"), m.value(QStringLiteral("title")).toString()},
                                   {QStringLiteral("url"), url.toString()},
                                   {QStringLiteral("host"), m.value(QStringLiteral("host")).toString()}});
    }
    // Un archivo de la red lleva su dirección: el móvil lo baja él mismo. Un
    // documento creado por el modelo no la tiene: se pide a `/api/file`.
    QJsonArray files;
    for (const QVariant& f : value(MessageModel::FilesRole).toList()) {
        const QVariantMap m = f.toMap();
        QJsonObject file{{QStringLiteral("name"), m.value(QStringLiteral("name")).toString()}};
        const QUrl url(m.value(QStringLiteral("url")).toString());
        if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")) {
            file.insert(QStringLiteral("url"), url.toString());
            file.insert(QStringLiteral("host"), url.host());
            file.insert(QStringLiteral("size"), m.value(QStringLiteral("size"), -1.0).toDouble());
        }
        if (m.value(QStringLiteral("document")).toBool())
            file.insert(QStringLiteral("document"), true);
        // Un fichero del PC que el modelo enseñó: también por `/api/file`, sin su ruta.
        if (m.value(QStringLiteral("local")).toBool()) {
            file.insert(QStringLiteral("local"), true);
            const double size = m.value(QStringLiteral("size"), -1.0).toDouble();
            file.insert(QStringLiteral("size"), size);
            // Para su lista en el cajón del agente: cuál es (sin decir dónde está), si es
            // texto que la página puede enseñar y en qué lenguaje.
            const QString path = m.value(QStringLiteral("path")).toString();
            file.insert(QStringLiteral("id"), QString::fromLatin1(QCryptographicHash::hash(
                                                  path.toUtf8(), QCryptographicHash::Sha1).toHex().left(16)));
            file.insert(QStringLiteral("text"), FilePreview::isText(path) && size <= double(FilePreview::kMaxText));
            file.insert(QStringLiteral("language"), FilePreview::language(path));
        }
        // Cuánto llevaba dicho el modelo al ofrecerlo, y su orden entre los comandos.
        for (const QString& key : {QStringLiteral("said"), QStringLiteral("seq")})
            if (m.contains(key))
                file.insert(key, m.value(key).toInt());
        files.append(file);
    }
    // Las tarjetas (el tiempo) van tal cual: son datos, y el móvil pone las palabras.
    const QJsonArray cards = QJsonArray::fromVariantList(value(MessageModel::CardsRole).toList());
    // Las herramientas que usó la respuesta, como las cuenta la ventana.
    QJsonArray tools;
    for (const QVariant& t : value(MessageModel::ToolsUsedRole).toList()) {
        const QVariantMap m = t.toMap();
        tools.append(QJsonObject{{QStringLiteral("name"), m.value(QStringLiteral("name")).toString()},
                                 {QStringLiteral("count"), m.value(QStringLiteral("count")).toInt()},
                                 {QStringLiteral("failed"), m.value(QStringLiteral("failed")).toInt()},
                                 {QStringLiteral("ms"), m.value(QStringLiteral("ms")).toDouble()}});
    }
    // De las imágenes creadas, cuántas hay ya hechas y si se está haciendo otra;
    // y cuánto texto había al pedir la primera (va encima de ella, como en la ventana).
    int generated = 0;
    bool pending = false;
    const QVariantList all = value(MessageModel::GeneratedRole).toList();
    const int said = all.isEmpty() ? 0 : all.first().toMap().value(QStringLiteral("said")).toInt();
    for (const QVariant& g : all) {
        if (g.toMap().value(QStringLiteral("pending")).toBool())
            pending = true;
        else
            ++generated;
    }
    return {{QStringLiteral("role"), value(MessageModel::RoleRole).toString()},
            {QStringLiteral("text"), value(MessageModel::TextRole).toString()},
            {QStringLiteral("thinking"), value(MessageModel::ThinkingRole).toString()},
            {QStringLiteral("note"), value(MessageModel::NoteRole).toString()},
            {QStringLiteral("compacted"), value(MessageModel::CompactedRole).toBool()},
            {QStringLiteral("activity"), value(MessageModel::ActivityRole).toString()},
            {QStringLiteral("activityKind"), value(MessageModel::ActivityKindRole).toString()},
            {QStringLiteral("images"), int(value(MessageModel::ImagesRole).toStringList().size())},
            {QStringLiteral("generated"), generated},
            {QStringLiteral("generating"), pending},
            {QStringLiteral("said"), said},
            {QStringLiteral("documents"), documents},
            {QStringLiteral("sources"), sources},
            {QStringLiteral("files"), files},
            {QStringLiteral("cards"), cards},
            {QStringLiteral("tools"), tools},
            {QStringLiteral("commands"), QJsonArray::fromVariantList(value(MessageModel::CommandsRole).toList())}};
}

QJsonArray RemoteServer::messagesJson() const {
    QJsonArray out;
    for (int row = 0; row < m_chat->messages()->rowCount(); ++row)
        out.append(messageJson(row));
    return out;
}

void RemoteServer::handlePair(QTcpSocket* socket, const HttpRequest& request) {
    // Quien llega aquí ya pasó por `accept` (la red de casa o Tailscale, con
    // su interruptor encendido). Ahora, la cuenta.
    const QJsonObject o = QJsonDocument::fromJson(request.body).object();
    const QString name = o.value(QLatin1String("name")).toString();
    const QString user = o.value(QLatin1String("user")).toString();
    const QString password = o.value(QLatin1String("password")).toString();
    const auto refuse = [this](QTcpSocket* socket, int status, const QString& why, int seconds = 0) {
        QJsonObject body{{QStringLiteral("error"), why}};
        if (seconds > 0)
            body.insert(QStringLiteral("seconds"), seconds);
        replyJson(socket, status, body);
    };
    // Entrar o crear la cuenta solo lo pide la página de este Hex. Otra web
    // abierta en un navegador de casa podría mandar un formulario aquí (y
    // crear ella la cuenta mientras no existe): un formulario no puede venir
    // como JSON, y lo que mande un navegador dice de qué página sale.
    if (!request.header("content-type").trimmed().toLower().startsWith("application/json"))
        return refuse(socket, 415, QStringLiteral("type"));
    if (!ownOrigin(request.header("origin"), request.header("host")))
        return refuse(socket, 403, QStringLiteral("origin"));
    const QPointer<QTcpSocket> asker(socket);
    const bool fromHome = !m_clients.value(socket).tailscale || m_policy.any;
    m_gate.enter(user, password, o.value(QLatin1String("create")).toBool(), fromHome,
                 socket->peerAddress().toString(), this, [this, asker, name, refuse](const AccountGate::Outcome& got) {
        // Comprobar la contraseña tarda: quien preguntó puede haberse ido.
        if (!asker || !m_clients.contains(asker))
            return;
        switch (got.entry) {
        case AccountGate::Entry::Ok:
            return replyJson(asker, 200, {{QStringLiteral("key"), m_devices.join(name)}});
        case AccountGate::Entry::Setup: return refuse(asker, 403, QStringLiteral("setup"));
        case AccountGate::Entry::SetupHome: return refuse(asker, 403, QStringLiteral("setup_home"));
        case AccountGate::Entry::Bad: return refuse(asker, 400, got.detail);
        case AccountGate::Entry::Wrong: return refuse(asker, 403, QStringLiteral("wrong"));
        case AccountGate::Entry::Wait: return refuse(asker, 429, QStringLiteral("wait"), got.seconds);
        }
    });
}

void RemoteServer::handleSend(QTcpSocket* socket, const HttpRequest& request) {
    if (m_chat->state() != ChatSession::State::Ready || m_chat->aside()) {
        replyJson(socket, 409, {{QStringLiteral("error"), QStringLiteral("busy")}});
        return;
    }
    const QJsonObject o = QJsonDocument::fromJson(request.body).object();
    const QString text = o.value(QLatin1String("text")).toString();
    const QJsonArray images = o.value(QLatin1String("images")).toArray();
    if (images.size() > kMaxImages || (!images.isEmpty() && !m_chat->vision())) {
        replyJson(socket, 400, {{QStringLiteral("error"), QStringLiteral("images")}});
        return;
    }
    // Cada foto se comprueba (que sea una imagen) y se deja en un fichero: la
    // sesión la copia al almacén al enviarla, como un adjunto de la ventana.
    if (!m_uploads)
        m_uploads = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/Hex-core-remote-XXXXXX"));
    QStringList paths;
    for (const QJsonValue& value : images) {
        const QByteArray data = QByteArray::fromBase64(value.toString().toLatin1());
        QImage image;
        if (!image.loadFromData(data)) {
            replyJson(socket, 400, {{QStringLiteral("error"), QStringLiteral("image")}});
            return;
        }
        const QString path = m_uploads->filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".jpg"));
        if (!image.save(path, "JPEG", 90)) {
            replyJson(socket, 500, {{QStringLiteral("error"), QStringLiteral("image")}});
            return;
        }
        paths.append(path);
    }
    // Los ficheros: se comprueba aquí que se pueden leer (un PDF con texto, o
    // texto), para decírselo al móvil en vez de mandar un mensaje a medias.
    const QJsonArray documents = o.value(QLatin1String("documents")).toArray();
    if (documents.size() > kMaxDocuments) {
        replyJson(socket, 400, {{QStringLiteral("error"), QStringLiteral("documents")}});
        return;
    }
    QStringList papers;
    for (const QJsonValue& value : documents) {
        const QString name = uploadName(value[QLatin1String("name")].toString());
        const QByteArray data = QByteArray::fromBase64(value[QLatin1String("data")].toString().toLatin1());
        Document read;
        QString why;
        if (data.isEmpty() || data.size() > kMaxDocumentBytes || !loadDocumentData(name, data, &read, &why)) {
            replyJson(socket, data.size() > kMaxDocumentBytes ? 413 : 400,
                      {{QStringLiteral("error"), QStringLiteral("document")},
                       {QStringLiteral("why"), why.isEmpty() ? name : QStringLiteral("%1: %2").arg(name, why)}});
            return;
        }
        // Cada uno en su carpeta: dos con el mismo nombre no se pisan.
        const QString folder = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QFile file(m_uploads->filePath(folder + QLatin1Char('/') + name));
        if (!QDir(m_uploads->path()).mkpath(folder) || !file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            replyJson(socket, 500, {{QStringLiteral("error"), QStringLiteral("document")}});
            return;
        }
        papers.append(file.fileName());
    }
    if (text.trimmed().isEmpty() && paths.isEmpty() && papers.isEmpty()) {
        replyJson(socket, 400, {{QStringLiteral("error"), QStringLiteral("empty")}});
        return;
    }
    // Los ficheros se quedan hasta que se cierra Hex (`m_uploads` es temporal):
    // si el almacén no pudo copiar una, el mensaje sigue apuntando a ella.
    m_chat->send(text, paths, papers, m_webAllowed && m_chat->webAvailable());
    replyJson(socket, 200, {{QStringLiteral("ok"), m_chat->state() != ChatSession::State::Ready}});
}

void RemoteServer::handleImage(QTcpSocket* socket, const HttpRequest& request) {
    // Solo las imágenes de los mensajes en pantalla, por su posición: nunca un
    // fichero que diga la petición.
    const int row = request.query.queryItemValue(QStringLiteral("row")).toInt();
    const QModelIndex index = m_chat->messages()->index(row);
    QString path;
    if (index.isValid() && request.query.hasQueryItem(QStringLiteral("gen"))) {
        const int i = request.query.queryItemValue(QStringLiteral("gen")).toInt();
        QVariantList done;
        for (const QVariant& g : index.data(MessageModel::GeneratedRole).toList())
            if (!g.toMap().value(QStringLiteral("pending")).toBool())
                done.append(g);
        path = done.value(i).toMap().value(QStringLiteral("path")).toString();
    } else if (index.isValid()) {
        const int i = request.query.queryItemValue(QStringLiteral("i")).toInt();
        path = QUrl(index.data(MessageModel::ImagesRole).toStringList().value(i)).toLocalFile();
    }
    QFile file(path);
    const QByteArray type = imageType(path);
    if (path.isEmpty() || type.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        reply(socket, 404, "text/plain", "not found");
        return;
    }
    reply(socket, 200, type, file.readAll());
}

void RemoteServer::sendFile(QTcpSocket* socket, const QString& path) {
    auto* file = new QFile(path, socket);
    if (path.isEmpty() || !file->open(QIODevice::ReadOnly)) {
        file->deleteLater();
        reply(socket, 404, "text/plain", "not found");
        return;
    }
    const QByteArray name = QUrl::toPercentEncoding(QFileInfo(path).fileName());
    // Un texto sin su codificación, el navegador del móvil lo lee como Latin-1
    // («maÃ±ana»): si el principio es UTF-8 válido, se dice.
    const QMimeType mime = QMimeDatabase().mimeTypeForFile(path);
    QByteArray type = mime.name().toLatin1();
    if (mime.inherits(QStringLiteral("text/plain"))) {
        const QByteArray head = file->peek(64 * 1024);
        QStringDecoder utf8(QStringDecoder::Utf8);
        (void)utf8.decode(head.left(head.size() - 3));   // un carácter partido al final no cuenta
        if (!utf8.hasError())
            type += "; charset=utf-8";
    }
    socket->write(httpHead(200, type, file->size(),
                           {{"Content-Disposition", "attachment; filename*=UTF-8''" + name}}));
    // A trozos, según los va llevándose la conexión: un archivo de cientos de
    // megas no se lee entero de golpe (ni en memoria ni parando la ventana).
    // Mientras sale, la conexión espera: no la corta el tope de las peticiones.
    if (m_clients.contains(socket))
        m_clients[socket].waiting = true;
    const auto pump = [socket, file] {
        constexpr qint64 kChunk = 256 * 1024;
        while (file->isOpen() && socket->bytesToWrite() < kChunk) {
            const QByteArray chunk = file->read(kChunk);
            if (chunk.isEmpty()) {
                file->close();
                socket->disconnectFromHost();
                return;
            }
            socket->write(chunk);
        }
    };
    connect(socket, &QTcpSocket::bytesWritten, file, pump);
    pump();
}

void RemoteServer::handleFile(QTcpSocket* socket, const HttpRequest& request) {
    // Solo un archivo ofrecido en un mensaje en pantalla, por su posición:
    // nunca un fichero ni una dirección que diga la petición.
    const QModelIndex index = m_chat->messages()->index(request.query.queryItemValue(QStringLiteral("row")).toInt());
    const QVariantList files = index.isValid() ? index.data(MessageModel::FilesRole).toList() : QVariantList();
    const QVariantMap entry = files.value(request.query.queryItemValue(QStringLiteral("i")).toInt()).toMap();
    if (entry.value(QStringLiteral("document")).toBool()) {
        sendFile(socket, m_chat->previewDocument(entry));   // lo escribió el modelo
        return;
    }
    // Uno de este equipo que el modelo enseñó (`show_file`): la ruta es la que
    // quedó guardada con la llamada, nunca una que traiga la petición.
    if (entry.value(QStringLiteral("local")).toBool()) {
        sendFile(socket, entry.value(QStringLiteral("path")).toString());
        return;
    }
    // Uno de la red lo baja este equipo, como al guardarlo desde la ventana, y
    // se le pasa al móvil. Cada dirección en su carpeta: dos con el mismo
    // nombre no se pisan, y la segunda vez ya está bajado.
    const QString address = entry.value(QStringLiteral("url")).toString();
    const QString scheme = QUrl(address).scheme();
    const QString name = QFileInfo(entry.value(QStringLiteral("name")).toString()).fileName();
    if ((scheme != QLatin1String("http") && scheme != QLatin1String("https")) || name.isEmpty()) {
        reply(socket, 404, "text/plain", "not found");
        return;
    }
    if (!m_chat->canDownload()) {
        reply(socket, 502, "text/plain", "no web access");
        return;
    }
    const QString key = QString::fromLatin1(QCryptographicHash::hash(address.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
    const QDir folder(downloadsFolder());
    if (!folder.mkpath(key)) {
        reply(socket, 500, "text/plain", "no room");
        return;
    }
    m_downloads.insert(folder.filePath(key));
    const QString path = folder.filePath(QStringLiteral("%1/%2").arg(key, name));
    if (QFileInfo::exists(path)) {
        sendFile(socket, path);
        return;
    }
    // Mientras baja, la conexión espera (no la corta el tope de las peticiones).
    m_clients[socket].waiting = true;
    auto* done = new QObject(socket);
    const auto finish = [this, socket, done, path](const QString& error) {
        done->deleteLater();
        if (!m_clients.contains(socket))
            return;
        if (error.isEmpty())
            sendFile(socket, path);
        else {
            QFile::remove(path);
            reply(socket, 502, "text/plain; charset=utf-8", error.toUtf8());
        }
    };
    connect(m_chat, &ChatSession::sourceSaved, done, [address, path, finish](const QString& url, const QString& saved, const QString& error) {
        if (url == address && (!error.isEmpty() || QFileInfo(saved) == QFileInfo(path)))
            finish(error);
    });
    QTimer::singleShot(kDownloadWaitMs, done, [finish] { finish(QStringLiteral("timeout")); });
    m_chat->saveSource(address, QUrl::fromLocalFile(path));
}

}
