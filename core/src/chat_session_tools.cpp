// ChatSession: las herramientas de un turno. Tomar las llamadas que escribe el
// modelo, ejecutarlas de una en una, cerrar la vuelta y devolvérsela; y lo que
// la persona hace después con lo ofrecido (guardar una fuente o un documento).
// `create_image` empieza aquí y sigue en chat_session_images.cpp.
#include "hexcore/chat_session.hpp"

#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "hexcore/document_writer.hpp"
#include "hexcore/thinking.hpp"

namespace hexcore {

using namespace detail;

namespace {
// Llamadas a herramientas que se le atienden al modelo en un mismo mensaje.
const int kMaxToolCalls = 8;
// Intentos fallidos de crear un documento en un mismo mensaje: con más, un
// modelo pequeño lo reintenta cada vez un poco peor.
const int kMaxDocumentFailures = 3;
// Cuánto texto de una página se le da como mucho, y por debajo de cuánto ya no
// merece la pena leer otra.
const int kMaxPageChars = 10000;
const int kMinPageChars = 1000;
}

void ChatSession::setWeb(WebSource* web) {
    if (m_web)
        m_web->disconnect(this);
    m_web = web;
    m_tools.setSource(web);
    if (m_web)
        connect(m_web, &WebSource::downloaded, this, &ChatSession::sourceSaved);
    emit webChanged();
}

void ChatSession::saveSource(const QString& url, const QUrl& target) {
    if (m_web && target.isLocalFile())
        m_web->download(url, target.toLocalFile());
}

void ChatSession::saveDocument(const QVariantMap& file, const QUrl& target) {
    const QString url = file.value(QStringLiteral("url")).toString();
    if (!target.isLocalFile()) {
        emit sourceSaved(url, {}, tr("that is not a folder on this computer"));
        return;
    }
    const QString path = target.toLocalFile();
    const QString error = writeDocument(file.value(QStringLiteral("format")).toString(),
                                        file.value(QStringLiteral("title")).toString(),
                                        file.value(QStringLiteral("content")).toString(), path);
    emit sourceSaved(url, error.isEmpty() ? QDir::toNativeSeparators(path) : QString(), error);
}

QString ChatSession::previewDocument(const QVariantMap& file) {
    // Cada documento en su carpeta: dos con el mismo nombre no se pisan.
    const QString key = file.value(QStringLiteral("url")).toString().section(QLatin1Char(':'), 1);
    QDir folder(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    if (key.isEmpty() || !folder.mkpath(QStringLiteral("Hex-core/") + key))
        return {};
    const QString path = folder.filePath(QStringLiteral("Hex-core/%1/%2").arg(key, file.value(QStringLiteral("name")).toString()));
    const QString error = writeDocument(file.value(QStringLiteral("format")).toString(),
                                        file.value(QStringLiteral("title")).toString(),
                                        file.value(QStringLiteral("content")).toString(), path);
    return error.isEmpty() ? path : QString();
}

void ChatSession::resetTools() {
    m_tools.cancel();
    m_turnTools = false;
    m_turnWeb = false;
    m_documentFailures = 0;
    m_toolMessages = {};
    m_toolRounds = {};
    m_calls.clear();
    m_results.clear();
    m_runningTools = false;
    m_toolCallsMade = 0;
    m_turnThinking.clear();
    m_turnSaid.clear();
    m_turnSources.clear();
    m_turnFiles.clear();
    m_turnImages = false;
    m_turnGenerated.clear();
    m_pendingImage.clear();
    m_appNote.clear();
    m_imageNudged = false;
    m_answerNudged = false;
}

// Lo que el modelo acaba de generar, si trae llamadas a herramientas: se toman y
// se empiezan a ejecutar. false si no las trae (o el turno no acabó de la forma
// normal): entonces es la respuesta, y sigue el camino de siempre. Una llamada
// a medias porque se cortó el tramo tampoco cuenta.
bool ChatSession::takeToolCalls(const QString& reason, const QString& visible) {
    if (m_stopRequested || (reason != QLatin1String("eos") && reason != QLatin1String("stop") &&
                            reason != QLatin1String("max_tokens")))
        return false;
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(m_answerPrefix + visible, model.thinkOpen, model.thinkClose,
                                              m_startsOpen, true);
    const ToolCallScan scan = scanToolCalls(parts.answer, model.tools, true);
    if (scan.calls.isEmpty())
        return false;
    // Lo que razonó antes de llamar se sigue viendo, y lo que le dijo a la persona
    // también: se queda mientras trabajan las herramientas (una imagen tarda) y
    // la respuesta final va detrás.
    if (!parts.thinking.isEmpty())
        m_turnThinking += (m_turnThinking.isEmpty() ? QString() : QStringLiteral("\n\n")) + parts.thinking;
    m_messages.setThinking(m_answerRow, m_turnThinking);
    m_turnSaid = withSaid(scan.text.trimmed());
    m_messages.setText(m_answerRow, m_turnSaid);
    m_answerPrefix.clear();
    m_rawBlock.clear();
    m_blocks = 1;
    m_rebuilt = false;
    // Lo que ha procesado ya lleva todas las imágenes de la conversación.
    m_engineImages = imagesIn(m_history) + imagesIn({m_pendingUser});
    m_calls = scan.calls;
    for (qsizetype i = 0; i < m_calls.size(); ++i)
        m_calls[i].id = QStringLiteral("call_%1_%2").arg(m_toolRounds.size()).arg(i);
    m_results.clear();
    m_runningTools = true;
    m_toolClock.start();
    runNextTool();
    return true;
}

// Tras usar herramientas acabó solo razonando, sin contestar ni llamar a nada
// (pasa sobre todo cuando una herramienta falla): se le pide una vez que
// conteste con lo que tiene. Si no, en pantalla se queda lo que dijo antes de
// las herramientas, a veces una promesa («déjame buscar…»).
bool ChatSession::nudgeForAnswer(const QString& reason, const QString& visible) {
    if (m_toolRounds.isEmpty() || m_answerNudged || !m_useTemplate || m_stopRequested ||
        (reason != QLatin1String("eos") && reason != QLatin1String("stop")))
        return false;
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(m_answerPrefix + visible, model.thinkOpen, model.thinkClose,
                                              m_startsOpen, true);
    if (!parts.answer.trimmed().isEmpty())
        return false;
    if (!parts.thinking.isEmpty()) {
        m_turnThinking += (m_turnThinking.isEmpty() ? QString() : QStringLiteral("\n\n")) + parts.thinking;
        m_messages.setThinking(m_answerRow, m_turnThinking);
    }
    m_answerNudged = true;
    m_appNote = QStringLiteral(
        "(Note from the app, not from the person: after using the tools you stopped without answering. Answer "
        "the person now with what you have. If a tool failed, say so briefly and offer what you can, or try "
        "another way with the tools.)");
    m_answerPrefix.clear();
    m_rawBlock.clear();
    m_blocks = 1;
    m_messages.setText(m_answerRow, m_turnSaid);
    m_engineImages = imagesIn(m_history) + imagesIn({m_pendingUser});
    dispatchTurn();
    return true;
}

QString ChatSession::withSaid(const QString& answer) const {
    if (m_turnSaid.isEmpty() || answer.trimmed().isEmpty())
        return m_turnSaid.isEmpty() ? answer : m_turnSaid;
    return m_turnSaid + QStringLiteral("\n\n") + answer;
}

// Ejecuta la siguiente llamada de la vuelta en curso o, si ya están todas, pone
// sus resultados en la conversación y le pide al modelo que siga.
void ChatSession::runNextTool() {
    if (m_results.size() < m_calls.size()) {
        const ToolCall& call = m_calls.at(m_results.size());
        const auto refuse = [&](const QString& why) {
            ToolResult result;
            result.callId = call.id;
            result.name = call.name;
            result.text = why;
            result.failed = true;
            toolFinished(result);
        };
        if (++m_toolCallsMade > kMaxToolCalls) {
            refuse(QStringLiteral("Error: the limit of %1 tool calls for this message has been reached. "
                                  "Answer now with what you have.").arg(kMaxToolCalls));
            return;
        }
        if (call.name == QLatin1String("create_document")) {
            // Pidió recordar algo y no un documento: lo guarda la memoria. El
            // modelo a veces creaba además un documento con ello.
            if (m_memory && m_memory->keepsMessage(m_pendingUser.value(QLatin1String("content")).toString())) {
                ToolResult result;
                result.callId = call.id;
                result.name = call.name;
                result.declined = true;
                result.text = QStringLiteral(
                    "Not created: Hex's memory keeps what the person asked you to remember, so no document is "
                    "needed. Do not call create_document for it. Just acknowledge it in one short sentence, in "
                    "the language they are writing in.");
                toolFinished(result);
                return;
            }
            if (m_documentFailures >= kMaxDocumentFailures) {
                refuse(QStringLiteral("Error: the document could not be created after %1 tries. Do not try again: "
                                      "tell the person in one sentence what went wrong, according to the last "
                                      "error, and ask whether to retry.").arg(kMaxDocumentFailures));
                return;
            }
            m_messages.setActivity(m_answerRow, tr("Creating the document…"), QStringLiteral("document"));
            ToolResult result = createDocument(call);
            result.callId = call.id;
            result.name = call.name;
            if (result.failed)
                ++m_documentFailures;
            toolFinished(result);
            return;
        }
        if (call.name == QLatin1String("create_image")) {
            const QString refused = beginImage(call);
            if (!refused.isEmpty())
                refuse(refused);
            return;
        }
        if (!m_turnWeb && (call.name == QLatin1String("web_search") || call.name == QLatin1String("web_read") ||
                           call.name == QLatin1String("web_download"))) {
            refuse(QStringLiteral("Error: the web is turned off for this message. Answer without it."));
            return;
        }
        if (call.name == QLatin1String("web_read") && pageRoom() < kMinPageChars) {
            refuse(QStringLiteral("Error: there is no room left in the conversation to read more pages. "
                                  "Answer now with what you have."));
            return;
        }
        m_messages.setActivity(m_answerRow, WebTools::activity(call));
        m_tools.run(call, qMin(pageRoom(), kMaxPageChars));
        return;
    }
    const QJsonArray round = closeRound();
    // Tras una vuelta sin la web, nada de la web.
    const bool withoutWeb = std::none_of(round.cbegin(), round.cend(), [](const QJsonValue& call) {
        return call[QLatin1String("name")].toString().startsWith(QLatin1String("web_"));
    });
    // Tras una imagen, el logo de Hex hasta que empiece a contestar.
    const bool drew = std::any_of(round.cbegin(), round.cend(), [](const QJsonValue& call) {
        return call[QLatin1String("name")].toString() == QLatin1String("create_image");
    });
    if (m_turnWeb && !withoutWeb)
        m_messages.setActivity(m_answerRow, tr("Using the web…"));
    else
        m_messages.setActivity(m_answerRow, tr("Writing the answer…"),
                               drew ? QStringLiteral("image") : QStringLiteral("document"));
    qsizetype added = 0;
    for (const QJsonValue& call : round)
        added += call[QLatin1String("result")].toString().size();
    if (m_contextUsed + int(added / 3) + headroom() > contextLength())
        dropOldest();
    dispatchTurn();
}

// La vuelta, terminada: como mensajes para la plantilla y como se guarda.
QJsonArray ChatSession::closeRound() {
    QJsonArray round;
    for (qsizetype i = 0; i < m_calls.size(); ++i) {
        QJsonObject entry{{QStringLiteral("name"), m_calls.at(i).name},
                          {QStringLiteral("arguments"), m_calls.at(i).arguments},
                          {QStringLiteral("result"), m_results.at(i).text}};
        if (m_results.at(i).ms > 0)
            entry.insert(QStringLiteral("ms"), double(m_results.at(i).ms));
        if (m_results.at(i).failed)
            entry.insert(QStringLiteral("failed"), true);
        if (m_results.at(i).declined)
            entry.insert(QStringLiteral("declined"), true);
        if (!m_results.at(i).url.isEmpty()) {
            entry.insert(QStringLiteral("url"), m_results.at(i).url);
            entry.insert(QStringLiteral("title"), m_results.at(i).title);
        }
        if (!m_results.at(i).document.isEmpty())
            entry.insert(QStringLiteral("document"), m_results.at(i).document);
        if (!m_results.at(i).image.isEmpty())
            entry.insert(QStringLiteral("image"), m_results.at(i).image);
        if (m_results.at(i).offered) {
            const WebFile& file = m_results.at(i).file;
            entry.insert(QStringLiteral("file"), QJsonObject{{QStringLiteral("url"), file.url},
                                                             {QStringLiteral("name"), file.name},
                                                             {QStringLiteral("size"), double(file.size)},
                                                             {QStringLiteral("type"), file.type}});
        }
        round.append(entry);
    }
    m_toolMessages = {};
    m_toolRounds.append(round);
    m_messages.setToolsUsed(m_answerRow, roundUsage(m_toolRounds));
    for (const QJsonValue& message : roundMessages(m_toolRounds))
        m_toolMessages.append(message);
    m_calls.clear();
    m_results.clear();
    m_runningTools = false;
    return round;
}

void ChatSession::toolFinished(const ToolResult& result) {
    if (!m_runningTools || m_results.size() >= m_calls.size() || result.callId != m_calls.at(m_results.size()).id)
        return;
    m_results.append(result);
    m_results.last().text = defuseMarks(result.text, modelMarks());
    if (m_results.last().ms <= 0 && m_toolClock.isValid())
        m_results.last().ms = qMax<qint64>(1, m_toolClock.elapsed());
    m_toolClock.start();
    if (!result.url.isEmpty()) {
        m_turnSources.append(sourceLabel(result.title, result.url));
        m_messages.setSources(m_answerRow, m_turnSources);
    }
    if (!result.document.isEmpty()) {
        const QVariantMap label = documentLabel(result.document);
        const bool repeated = std::any_of(m_turnFiles.cbegin(), m_turnFiles.cend(), [&](const QVariant& f) {
            return f.toMap().value(QStringLiteral("url")) == label.value(QStringLiteral("url"));
        });
        if (!repeated) {
            m_turnFiles.append(label);
            m_messages.setFiles(m_answerRow, m_turnFiles);
        }
    }
    if (result.offered) {
        const QVariantMap label = fileLabel(QJsonObject{{QStringLiteral("url"), result.file.url},
                                                        {QStringLiteral("name"), result.file.name},
                                                        {QStringLiteral("size"), double(result.file.size)},
                                                        {QStringLiteral("type"), result.file.type}});
        const bool repeated = std::any_of(m_turnFiles.cbegin(), m_turnFiles.cend(), [&](const QVariant& f) {
            return f.toMap().value(QStringLiteral("url")) == label.value(QStringLiteral("url"));
        });
        if (!repeated) {
            m_turnFiles.append(label);
            m_messages.setFiles(m_answerRow, m_turnFiles);
        }
    }
    runNextTool();
}

// Las marcas especiales del modelo que anuncia el motor.
QStringList ChatSession::modelMarks() const {
    const ModelInfo& model = m_runtime.model();
    return {model.bosToken, model.eosToken, model.thinkOpen, model.thinkClose, model.tools.callOpen,
            model.tools.callClose, model.tools.responseOpen, model.tools.responseClose};
}

// Cuántos caracteres de una página caben ahora: la mitad de lo que queda libre
// del contexto, a unos tres caracteres por token, descontando lo que ya trae la
// vuelta en curso.
int ChatSession::pageRoom() const {
    qsizetype pending = 0;
    for (const ToolResult& result : m_results)
        pending += result.text.size();
    const int free = contextLength() - m_contextUsed - headroom() - int(pending / 3);
    return qMax(0, free / 2 * 3);
}

}
