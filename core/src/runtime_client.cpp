#include "hexcore/runtime_client.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

namespace hexcore {

namespace {
const int kProtocol = 2;
// Lo más que puede ocupar una imagen que llega del motor.
const qint64 kMaxImageBytes = 1024ll * 1024 * 1024;
const qint64 kMaxVideoBytes = 2 * kMaxImageBytes;
}

static bool ensureExecutable(const QString& program) {
#if defined(Q_OS_WIN)
    Q_UNUSED(program)
    return true;
#else
    const QFileInfo info(program);
    if (!info.isFile() || info.isExecutable())
        return true;
    return QFile::setPermissions(program, QFile::permissions(program) | QFileDevice::ExeOwner | QFileDevice::ExeUser
                                              | QFileDevice::ExeGroup | QFileDevice::ExeOther)
           && QFileInfo(program).isExecutable();
#endif
}

RuntimeClient::RuntimeClient(QObject* parent) : QObject(parent) {
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &RuntimeClient::readEvents);
    connect(&m_process, &QProcess::readyReadStandardError, this, &RuntimeClient::readDiagnostics);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        // Con permiso de ejecución y aun así «Permission denied»: la carpeta no deja ejecutar nada.
        const QFileInfo program(m_process.program());
        if (program.isFile() && program.isExecutable()
            && m_process.errorString().contains(QLatin1String("Permission denied"), Qt::CaseInsensitive))
            fail(tr("Could not launch the engine: the folder %1 does not allow running programs (mounted with noexec?). "
                    "Install the engine in another folder.")
                     .arg(QDir::toNativeSeparators(program.absolutePath())));
        else
            fail(tr("Could not launch the engine: %1").arg(m_process.errorString()));
    });
    connect(&m_process, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus) {
        // Lo que quedara sin salto de línea al morir el proceso.
        readEvents();
        readDiagnostics();
        if (m_state == State::Starting && !m_loadError.isEmpty() && noRoomOnCard(m_loadError))
            fail(tr("The graphics card has no room for this model. If another program is using it (a game, another "
                    "engine…), close it and press Retry; if not, choose a smaller variant in Settings › Models."));
        else if (m_state == State::Starting && !m_loadError.isEmpty())
            fail(tr("The engine could not load the model: %1").arg(m_loadError));
        else if (m_state == State::Starting)
            fail(tr("The engine exited before it was ready (code %1).").arg(exitCode));
        else if (m_state == State::Ready)
            m_state = State::Stopped;
        emit stopped();
    });
}

RuntimeClient::~RuntimeClient() {
    if (m_socket) {
        m_socket->disconnect(this);
        if (m_socket->state() == QAbstractSocket::ConnectedState) {
            m_socket->write(m_cipher.seal(kEngineBye));
            m_socket->flush();
            m_socket->disconnectFromHost();
        }
        return;
    }
    if (m_process.state() == QProcess::NotRunning)
        return;
    // Sin señales hacia un objeto a medio destruir.
    m_process.disconnect(this);
    m_process.write(kEngineBye);
    m_process.closeWriteChannel();
    if (!m_process.waitForFinished(3000)) {
        m_process.kill();
        m_process.waitForFinished(2000);
    }
}

bool RuntimeClient::running() const {
    if (m_remote)
        return m_remoteOpen;
    return m_process.state() != QProcess::NotRunning;
}

void RuntimeClient::write(const QByteArray& bytes) {
    if (m_remote) {
        if (m_socket)
            m_socket->write(m_cipher.seal(bytes));
        return;
    }
    m_process.write(bytes);
}

void RuntimeClient::start(const QString& program, const QStringList& arguments) {
    if (running())
        return;
    m_stdout.clear();
    m_stderr.clear();
    m_binaryLeft = 0;
    m_binary.clear();
    m_loadError.clear();
    m_model = {};
    m_state = State::Starting;
    m_remote = isRemote(program);
    if (m_remote) {
        startRemote(program, arguments);
        return;
    }
    // Un motor que se instaló sin permiso de ejecución (Hex 0.5.3 en Linux): se le pone ahora.
    if (!ensureExecutable(program)) {
        m_process.setProgram(program);
        fail(tr("Could not launch the engine: %1 cannot be made executable.").arg(QDir::toNativeSeparators(program)));
        return;
    }
    m_process.start(program, arguments);
}

QString RuntimeClient::send(QJsonObject request) {
    if (m_state != State::Ready)
        return {};
    const QString id = QStringLiteral("h%1").arg(m_nextId++);
    request.insert(QStringLiteral("request_id"), id);
    write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    return id;
}

QString RuntimeClient::requestChatTemplate() {
    return send({{QStringLiteral("type"), QStringLiteral("chat_template")}});
}

QString RuntimeClient::sendImage(const QByteArray& rgb, int width, int height, int stride, bool alpha) {
    if (m_state != State::Ready)
        return {};
    const QString id = QStringLiteral("h%1").arg(m_nextId++);
    const QJsonObject header{{QStringLiteral("type"), QStringLiteral("attachment")},
                             {QStringLiteral("request_id"), id},
                             {QStringLiteral("kind"), alpha ? QStringLiteral("rgba8") : QStringLiteral("rgb8")},
                             {QStringLiteral("width"), width},
                             {QStringLiteral("height"), height},
                             {QStringLiteral("stride"), stride},
                             {QStringLiteral("bytes"), rgb.size()}};
    // Los bytes van pegados a su cabecera, sin nada entre medias.
    write(QJsonDocument(header).toJson(QJsonDocument::Compact) + '\n' + rgb + '\n');
    return id;
}

QString RuntimeClient::sendTurn(const QJsonArray& messages, const QJsonObject& generation,
                                const QString& session, const QStringList& attachments) {
    QJsonObject g = generation;
    // Sin esto no hay `turn_started`, y es lo que permite cancelar con seguridad.
    if (!g.contains(QStringLiteral("prefill_progress")))
        g.insert(QStringLiteral("prefill_progress"), true);
    QJsonObject request{{QStringLiteral("type"), QStringLiteral("turn")},
                        {QStringLiteral("session"), session},
                        {QStringLiteral("messages"), messages},
                        {QStringLiteral("generation"), g}};
    if (!attachments.isEmpty())
        request.insert(QStringLiteral("attachment_ids"), QJsonArray::fromStringList(attachments));
    return send(request);
}

QString RuntimeClient::requestImage(const QJsonObject& params) {
    QJsonObject request = params;
    request.insert(QStringLiteral("type"), QStringLiteral("image"));
    return send(request);
}

QString RuntimeClient::requestVideo(const QJsonObject& params) {
    QJsonObject request = params;
    request.insert(QStringLiteral("type"), QStringLiteral("video"));
    return send(request);
}

QString RuntimeClient::cancel(const QString& turnId) {
    return send({{QStringLiteral("type"), QStringLiteral("cancel")},
                 {QStringLiteral("target"), turnId}});
}

void RuntimeClient::shutdown() {
    if (!running())
        return;
    if (m_state == State::Ready) {
        send({{QStringLiteral("type"), QStringLiteral("shutdown")}, {QStringLiteral("immediate"), true}});
        return;
    }
    // Aún cargando el modelo: no lee stdin, así que no hay cierre ordenado posible.
    abort();
}

void RuntimeClient::abort() {
    if (!running())
        return;
    if (m_remote) {
        // Al otro lado, cortar la conexión cierra su motor.
        if (m_socket)
            m_socket->abort();
        remoteEnded();
        return;
    }
    m_process.kill();
}

// Lo que dice el otro lado no se cree sin más: un motor prestado falso tumbaría
// a Hex anunciando algo enorme. Una imagen, como mucho cuatro bytes por píxel;
// un video, lo que ocuparían sus fotogramas en crudo (el fichero hecho es
// siempre mucho menos) y nunca más de 2 GB.
static qint64 mostBytes(const QJsonObject& event, bool video) {
    const qint64 width = qBound(qint64(0), event.value(QStringLiteral("width")).toInteger(), qint64(1) << 16);
    const qint64 height = qBound(qint64(0), event.value(QStringLiteral("height")).toInteger(), qint64(1) << 16);
    if (!video)
        return qMin(kMaxImageBytes, width * height * 4);
    const qint64 frames = qBound(qint64(0), event.value(QStringLiteral("frames")).toInteger(), qint64(1) << 14);
    if (width * height == 0 || frames == 0)
        return 0;
    return qMin(kMaxVideoBytes / (width * height * 3), frames) * width * height * 3;
}

// Ya llegaron todos los bytes tras la línea de resultado.
void RuntimeClient::binaryDone() {
    const QJsonObject event = std::exchange(m_binaryEvent, {});
    const QByteArray bytes = std::exchange(m_binary, {});
    const QString id = event.value(QStringLiteral("request_id")).toString();
    if (event.value(QStringLiteral("type")).toString() == QLatin1String("video_result"))
        emit videoReceived(id, event, bytes);
    else
        emit imageReceived(id, event, bytes);
}

void RuntimeClient::readEvents() {
    m_stdout += m_remote ? remoteRead() : m_process.readAllStandardOutput();
    for (;;) {
        // Tras un `image_result` o `video_result` vienen sus bytes tal cual, y luego
        // un salto de línea.
        if (m_binaryLeft > 0) {
            const qint64 take = qMin<qint64>(m_binaryLeft, m_stdout.size());
            m_binary += m_stdout.left(take);
            m_stdout.remove(0, take);
            m_binaryLeft -= take;
            if (m_binaryLeft > 0)
                return;
            binaryDone();
            continue;
        }
        const qsizetype end = m_stdout.indexOf('\n');
        if (end < 0)
            return;
        const QByteArray line = m_stdout.left(end).trimmed();
        m_stdout.remove(0, end + 1);
        if (line.isEmpty())
            continue;
        QJsonParseError error;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &error);
        if (!doc.isObject()) {
            // stdout es solo protocolo; una línea que no lo sea se enseña, no se traga.
            emit diagnostic(QStringLiteral("línea de stdout que no es JSON: ") +
                            QString::fromUtf8(line.left(200)));
            continue;
        }
        const QJsonObject event = doc.object();
        const QString type = event.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("image_result") || type == QLatin1String("video_result")) {
            emit eventReceived(event);
            const qint64 bytes = event.value(QStringLiteral("bytes")).toInteger();
            if (bytes < 0 || bytes > mostBytes(event, type == QLatin1String("video_result"))) {
                m_stdout.clear();
                fail(type == QLatin1String("video_result")
                         ? tr("The engine announced a video of an impossible size.")
                         : tr("The engine announced an image of an impossible size."));
                if (m_remote) {
                    if (m_socket)
                        m_socket->abort();
                    remoteEnded();
                } else {
                    m_process.kill();
                }
                return;
            }
            m_binaryEvent = event;
            m_binary.clear();
            m_binary.reserve(bytes);
            m_binaryLeft = bytes;
            if (bytes <= 0)
                binaryDone();
            continue;
        }
        handle(event);
    }
}

// El motor dice así que el modelo no cabe en la tarjeta: «no cabe una ventana de
// N tokens: quedan X MiB libres…», o lo que contesta CUDA al pedir memoria. El
// detalle queda en el registro; a la persona se le dice qué puede hacer.
bool RuntimeClient::noRoomOnCard(const QString& error) {
    return error.contains(QLatin1String("no cabe"), Qt::CaseInsensitive)
        || error.contains(QLatin1String("out of memory"), Qt::CaseInsensitive)
        || error.contains(QLatin1String("MiB libres"), Qt::CaseInsensitive);
}

void RuntimeClient::readDiagnostics() {
    m_stderr += m_process.readAllStandardError();
    qsizetype end;
    while ((end = m_stderr.indexOf('\n')) >= 0) {
        const QByteArray line = m_stderr.left(end).trimmed();
        m_stderr.remove(0, end + 1);
        if (!line.isEmpty())
            diagnosticLine(line);
    }
}

void RuntimeClient::diagnosticLine(const QByteArray& line) {
    // El motor explica así por qué no carga: «[runtime] no pude cargar el modelo: …».
    static const QByteArray kLoadError = "no pude cargar el modelo: ";
    const qsizetype at = line.indexOf(kLoadError);
    if (m_state == State::Starting && line.startsWith("[runtime]") && at >= 0)
        m_loadError = QString::fromUtf8(line.mid(at + kLoadError.size())).trimmed();
    emit diagnostic(QString::fromUtf8(line));
}

void RuntimeClient::handle(const QJsonObject& event) {
    emit eventReceived(event);
    const QString type = event.value(QStringLiteral("type")).toString();
    const QString id = event.value(QStringLiteral("request_id")).toString();

    if (type == QLatin1String("diagnostic")) {
        // El stderr del motor de otro equipo, que llega por la conexión.
        diagnosticLine(event.value(QStringLiteral("line")).toString().toUtf8());
    } else if (type == QLatin1String("ready")) {
        if (m_state != State::Starting)
            return;
        const int protocol = event.value(QStringLiteral("protocol")).toInt();
        if (protocol != kProtocol) {
            fail(tr("The engine speaks protocol %1 and this client speaks %2.")
                     .arg(protocol).arg(kProtocol));
            if (m_remote && m_socket)
                m_socket->abort();
            else
                m_process.kill();
            return;
        }
        const QJsonObject m = event.value(QStringLiteral("model")).toObject();
        m_model.kind = m.value(QStringLiteral("kind")).toString(QStringLiteral("text"));
        const QJsonObject image = m.value(QStringLiteral("image")).toObject();
        if (!image.isEmpty())
            m_model.image = ImageInfo::fromAnnouncement(image);
        const QJsonObject video = m.value(QStringLiteral("video")).toObject();
        if (!video.isEmpty())
            m_model.video = VideoInfo::fromAnnouncement(video);
        m_model.architecture = m.value(QStringLiteral("architecture")).toString();
        m_model.maxSeqLen = m.value(QStringLiteral("max_seq_len")).toInt();
        m_model.multimodal = m.value(QStringLiteral("multimodal")).toBool();
        m_model.visionDropped = m.value(QStringLiteral("vision_dropped")).toBool();
        m_model.chatTemplateBytes = m.value(QStringLiteral("chat_template_bytes")).toInt();
        m_model.announcesTokens = m.contains(QStringLiteral("bos_token"));
        m_model.bosToken = m.value(QStringLiteral("bos_token")).toString();
        m_model.eosToken = m.value(QStringLiteral("eos_token")).toString();
        const QJsonObject thinking = m.value(QStringLiteral("thinking")).toObject();
        m_model.thinkOpen = thinking.value(QStringLiteral("open")).toString();
        m_model.thinkClose = thinking.value(QStringLiteral("close")).toString();
        m_model.tools = ToolFormat::fromAnnouncement(m.value(QStringLiteral("tools")));
        m_model.sampling = m.value(QStringLiteral("sampling")).toObject();
        m_state = State::Ready;
        emit ready();
    } else if (type == QLatin1String("progress")) {
        emit generationProgress(id, event.value(QStringLiteral("phase")).toString(),
                                event.value(QStringLiteral("step")).toInt(),
                                event.value(QStringLiteral("steps")).toInt(),
                                qBound(-1.0, event.value(QStringLiteral("fraction")).toDouble(-1), 1.0));
    } else if (type == QLatin1String("prefill_progress")) {
        emit prefillProgress(id, event.value(QStringLiteral("processed_tokens")).toInt(),
                             event.value(QStringLiteral("total_tokens")).toInt());
    } else if (type == QLatin1String("turn_started")) {
        emit turnStarted(id);
    } else if (type == QLatin1String("text_delta")) {
        emit textDelta(id, event.value(QStringLiteral("text")).toString());
    } else if (type == QLatin1String("completed")) {
        emit turnCompleted(id, event);
    } else if (type == QLatin1String("result")) {
        if (event.contains(QStringLiteral("chat_template")))
            emit chatTemplateReceived(id, event.value(QStringLiteral("chat_template")).toString());
        emit requestSucceeded(id, event);
    } else if (type == QLatin1String("error")) {
        const QString code = event.value(QStringLiteral("code")).toString();
        const QString message = event.value(QStringLiteral("message")).toString();
        if (m_state == State::Starting) {
            // Un error antes de `ready` es un arranque fallido (modelo que no
            // carga, o el otro equipo que no presta su motor).
            if (code.startsWith(QLatin1String("hex_")))
                m_remoteError = refusal(code, message);
            fail(code.startsWith(QLatin1String("hex_")) ? m_remoteError : message.isEmpty() ? code : message);
            // El otro equipo cierra tras decirlo; aquí no se espera a que lo haga.
            if (m_remote) {
                if (m_socket)
                    m_socket->abort();
                remoteEnded();
            }
            return;
        }
        emit requestFailed(id, code, message, event);
    }
}

void RuntimeClient::fail(const QString& reason) {
    if (m_state == State::Failed)
        return;
    m_state = State::Failed;
    emit failed(reason);
}

}
