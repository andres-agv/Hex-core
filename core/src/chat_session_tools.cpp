// ChatSession: las herramientas de un turno. Tomar las llamadas que escribe el
// modelo, ejecutarlas de una en una, cerrar la vuelta y devolvérsela; y lo que
// la persona hace después con lo ofrecido (guardar una fuente o un documento).
// `create_image` empieza aquí y sigue en chat_session_images.cpp.
#include "hexcore/chat_session.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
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
// En modo agente encadenar llamadas es el trabajo: el tope es más alto.
const int kMaxAgentToolCalls = 24;
// Cuántas búsquedas en la web por mensaje: de la cuarta en adelante suelen ser
// la misma con otras palabras, y cada una es otra vuelta entera del modelo.
const int kMaxSearches = 3;

// «a, b y c», en inglés: para decirle al modelo qué herramientas tiene.
QString listed(const QStringList& names) {
    if (names.size() < 2)
        return names.join(QString());
    return names.mid(0, names.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + names.last();
}
}

void ChatSession::setWeb(WebSource* web) {
    if (m_web)
        m_web->disconnect(this);
    m_web = web;
    m_webTools.setSource(web);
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

void ChatSession::chooseTools(bool web) {
    QList<ChatTool*> tools;
    if (agent()) {
        // Las del catálogo que la persona eligió para esta conversación y que el
        // perfil del modelo admite; las del chat no entran.
        if (canUseTools())
            for (ChatTool* tool : std::as_const(m_agentCatalog)) {
                const ToolInfo info = tool->info();
                if (m_agentTools.contains(info.id) && m_agentProfile.allows(info.id, info.within))
                    tools.append(tool);
            }
    } else if (canUseTools()) {
        if (web && webAvailable())
            tools.append(&m_webTools);
        tools.append(m_documentTool);
        // Con el motor de otro equipo el modelo de imagen es un nombre de
        // fichero de allí: aquí no está, y no hay que buscarlo.
        if (m_imageChat && !m_images.model().isEmpty() &&
            (m_runtime.remote() || QFileInfo::exists(m_images.model())))
            tools.append(m_imageTool);
    }
    m_toolBox.setActive(tools);
}

QVariantList ChatSession::agentCatalog() const {
    QVariantList catalog;
    for (const ChatTool* tool : m_agentCatalog) {
        const ToolInfo info = tool->info();
        catalog.append(QVariantMap{{QStringLiteral("id"), info.id},
                                   {QStringLiteral("title"), info.title},
                                   {QStringLiteral("summary"), info.summary},
                                   {QStringLiteral("changes"), info.changes},
                                   {QStringLiteral("within"), info.within},
                                   {QStringLiteral("icon"), info.icon}});
    }
    return catalog;
}

void ChatSession::setAgentProfile(const AgentProfile& catalog, const QJsonObject& local) {
    const AgentProfile profile = catalog.overriddenBy(local);
    if (profile == m_agentProfile && catalog == m_agentModelProfile)
        return;
    m_agentProfile = profile;
    m_agentModelProfile = catalog;
    emit agentProfileChanged();
}

void ChatSession::setAgentTools(const QStringList& tools) {
    if (m_state == State::Generating)
        return;
    // En el orden del catálogo, solo las que existen y, de las que cuelgan de
    // otra, solo con esa puesta.
    QStringList chosen;
    for (const ChatTool* tool : std::as_const(m_agentCatalog)) {
        const ToolInfo info = tool->info();
        if (tools.contains(info.id) && (info.within.isEmpty() || tools.contains(info.within)))
            chosen.append(info.id);
    }
    if (chosen == m_agentTools)
        return;
    m_agentTools = chosen;
    emit agentToolsChanged();
}

ChatTool* ChatSession::agentTool(const QString& id) const {
    for (ChatTool* tool : m_agentCatalog)
        if (tool->info().id == id)
            return tool;
    return nullptr;
}

void ChatSession::answerPermission(bool allowed) {
    if (!m_permissionTool)
        return;
    ChatTool* tool = m_permissionTool;
    // Lo que contestó queda con la llamada: en la respuesta sale una línea
    // con el botón que pulsó y sobre qué, también al reabrir.
    const QVariantList items = m_permission.value(QStringLiteral("items")).toList();
    QJsonArray paths;
    for (qsizetype i = 0; i < items.size() && i < 20; ++i)
        paths.append(items.at(i).toMap().value(QStringLiteral("path")).toString());
    m_turn.permissionAnswer = {
        {QStringLiteral("allowed"), allowed},
        {QStringLiteral("choice"), m_permission.value(allowed ? QStringLiteral("accept") : QStringLiteral("decline"))
                                       .toString()},
        {QStringLiteral("paths"), paths},
        {QStringLiteral("count"), int(items.size())},
        {QStringLiteral("total"), m_permission.value(QStringLiteral("total")).toString()},
        {QStringLiteral("permanent"), m_permission.value(QStringLiteral("permanent")).toBool()}};
    clearPermission();
    tool->permit(allowed);
}

// Ya no se espera permiso de nadie (se contestó, o el turno se paró).
void ChatSession::clearPermission() {
    if (!m_permissionTool && m_permission.isEmpty())
        return;
    m_permissionTool = nullptr;
    m_permission.clear();
    emit permissionChanged();
}

void ChatSession::resetTools() {
    clearPermission();
    for (ChatTool* tool : m_toolBox.all()) {
        tool->cancel();
        tool->beginMessage();
    }
    m_toolBox.setActive({});
}

// Lo que el modelo acaba de generar, si trae llamadas a herramientas: se toman y
// se empiezan a ejecutar. false si no las trae (o el turno no acabó de la forma
// normal): entonces es la respuesta, y sigue el camino de siempre. Una llamada
// a medias porque se cortó el tramo tampoco cuenta.
bool ChatSession::takeToolCalls(const QString& reason, const QString& visible) {
    if (m_turn.stopRequested || (reason != QLatin1String("eos") && reason != QLatin1String("stop") &&
                            reason != QLatin1String("max_tokens")))
        return false;
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(m_turn.answerPrefix + visible, model.thinkOpen, model.thinkClose,
                                              m_turn.startsOpen, true);
    const ToolCallScan scan = scanToolCalls(parts.answer, model.tools, true);
    if (scan.calls.isEmpty())
        return false;
    // Lo que razonó antes de llamar se sigue viendo, y lo que le dijo a la persona
    // también: se queda mientras trabajan las herramientas (una imagen tarda) y
    // la respuesta final va detrás.
    if (!parts.thinking.isEmpty())
        m_turn.thinking += (m_turn.thinking.isEmpty() ? QString() : QStringLiteral("\n\n")) + parts.thinking;
    m_turn.thinkingSpent += int((parts.thinking.size() + 2) / 3);
    showThinking(m_turn.thinking);
    m_turn.roundThinking = parts.thinking.trimmed();
    m_turn.roundSaid = scan.text.trimmed();
    m_turn.said = withSaid(m_turn.roundSaid);
    showText(m_turn.said);
    m_turn.answerPrefix.clear();
    m_turn.rawBlock.clear();
    m_turn.blocks = 1;
    m_turn.rebuilt = false;
    // Lo que ha procesado ya lleva todas las imágenes de la conversación.
    m_engineImages = imagesIn(m_history) + imagesIn({m_turn.user});
    m_turn.calls = scan.calls;
    for (qsizetype i = 0; i < m_turn.calls.size(); ++i)
        m_turn.calls[i].id = QStringLiteral("call_%1_%2").arg(m_turn.toolRounds.size()).arg(i);
    m_turn.results.clear();
    m_turn.phase = TurnState::Phase::RunningTools;
    m_turn.toolClock.start();
    runNextTool();
    return true;
}

// Tras usar herramientas acabó solo razonando, sin contestar ni llamar a nada
// (pasa sobre todo cuando una herramienta falla): se le pide una vez que
// conteste con lo que tiene. Si no, en pantalla se queda lo que dijo antes de
// las herramientas, a veces una promesa («déjame buscar…»).
bool ChatSession::nudgeForAnswer(const QString& reason, const QString& visible) {
    if (m_turn.toolRounds.isEmpty() || m_turn.answerNudged || !m_engine.usesTemplate() || m_turn.stopRequested ||
        (reason != QLatin1String("eos") && reason != QLatin1String("stop")))
        return false;
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(m_turn.answerPrefix + visible, model.thinkOpen, model.thinkClose,
                                              m_turn.startsOpen, true);
    if (!parts.answer.trimmed().isEmpty())
        return false;
    if (!parts.thinking.isEmpty()) {
        m_turn.thinking += (m_turn.thinking.isEmpty() ? QString() : QStringLiteral("\n\n")) + parts.thinking;
        m_turn.thinkingSpent += int((parts.thinking.size() + 2) / 3);
        showThinking(m_turn.thinking);
    }
    m_turn.answerNudged = true;
    m_turn.appNote = QStringLiteral(
        "(Note from the app, not from the person: after using the tools you stopped without answering. Answer "
        "the person now with what you have. If a tool failed, say so briefly and offer what you can, or try "
        "another way with the tools. Keep answering in the person's language.)");
    m_turn.answerPrefix.clear();
    m_turn.rawBlock.clear();
    m_turn.blocks = 1;
    showText(m_turn.said);
    m_engineImages = imagesIn(m_history) + imagesIn({m_turn.user});
    dispatchTurn();
    return true;
}

QString ChatSession::withSaid(const QString& answer) const {
    if (m_turn.said.isEmpty() || answer.trimmed().isEmpty())
        return m_turn.said.isEmpty() ? answer : m_turn.said;
    return m_turn.said + QStringLiteral("\n\n") + answer;
}

// Ejecuta la siguiente llamada de la vuelta en curso o, si ya están todas, pone
// sus resultados en la conversación y le pide al modelo que siga.
void ChatSession::runNextTool() {
    // Se paró mientras una herramienta cambiaba algo: ya se sabe qué hizo.
    if (m_turn.stopRequested) {
        closeStopped();
        return;
    }
    if (m_turn.results.size() < m_turn.calls.size()) {
        const ToolCall& call = m_turn.calls.at(m_turn.results.size());
        const auto refuse = [&](const QString& why) {
            ToolResult result;
            result.callId = call.id;
            result.name = call.name;
            result.text = why;
            result.failed = true;
            toolFinished(result);
        };
        const int limit = agent() ? kMaxAgentToolCalls : kMaxToolCalls;
        if (++m_turn.toolCallsMade > limit) {
            refuse(QStringLiteral("Error: the limit of %1 tool calls for this message has been reached. "
                                  "Answer now with what you have.").arg(limit));
            return;
        }
        if (call.name == QLatin1String("web_search")) {
            // La misma búsqueda otra vez no trae nada nuevo.
            const QString query = call.arguments.value(QLatin1String("query")).toString().simplified().toLower();
            if (m_turn.searches.contains(query)) {
                refuse(QStringLiteral("Error: you already searched for that in this message. Read one of the "
                                      "results with web_read, or answer with what you have."));
                return;
            }
            if (m_turn.searches.size() >= kMaxSearches) {
                refuse(QStringLiteral("Error: the limit of %1 web searches for this message has been reached. "
                                      "Read one of the results you already have with web_read, or answer now "
                                      "with what you have.").arg(kMaxSearches));
                return;
            }
            m_turn.searches.append(query);
        }
        // La misma llamada con los mismos argumentos daría lo mismo.
        const QString made = call.name + QLatin1Char(' ') +
                             QString::fromUtf8(QJsonDocument(call.arguments).toJson(QJsonDocument::Compact));
        if (m_turn.callsMade.contains(made)) {
            refuse(QStringLiteral("Error: you already made this same call in this message, and its result is above. "
                                  "Use that result, try something different, or answer now with what you have."));
            return;
        }
        m_turn.callsMade.append(made);
        ChatTool* tool = m_toolBox.find(call.name);
        if (!tool) {
            refuse(QStringLiteral("Error: there is no tool called %1. The tools are %2.")
                       .arg(call.name, listed(m_toolBox.names())));
            return;
        }
        if (!m_toolBox.isActive(tool)) {
            refuse(tool->unavailable());
            return;
        }
        const ToolActivity activity = tool->running(call);
        showActivity(activity.text, activity.kind);
        ChatEvent started;
        started.type = ChatEvent::Type::ToolStarted;
        started.name = call.name;
        started.arguments = call.arguments;
        tellTurn(started);
        ToolContext context;
        context.userText = m_turn.user.value(QLatin1String("content")).toString();
        context.room = pageRoom();
        context.memory = turnMemory();
        tool->run(call, context);
        return;
    }
    const QJsonArray round = closeRound();
    // Mientras sigue, lo que diga la herramienta de la última llamada.
    const ChatTool* last = round.isEmpty() ? nullptr
                                           : m_toolBox.find(round.last()[QLatin1String("name")].toString());
    const ToolActivity activity = last && m_toolBox.isActive(last) ? last->afterwards()
                                                                   : m_documentTool->afterwards();
    showActivity(activity.text, activity.kind);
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
    for (qsizetype i = 0; i < m_turn.calls.size(); ++i) {
        QJsonObject entry{{QStringLiteral("name"), m_turn.calls.at(i).name},
                          {QStringLiteral("arguments"), m_turn.calls.at(i).arguments},
                          {QStringLiteral("result"), m_turn.results.at(i).text}};
        if (m_turn.results.at(i).ms > 0)
            entry.insert(QStringLiteral("ms"), double(m_turn.results.at(i).ms));
        if (m_turn.results.at(i).failed)
            entry.insert(QStringLiteral("failed"), true);
        if (m_turn.results.at(i).declined)
            entry.insert(QStringLiteral("declined"), true);
        if (!m_turn.results.at(i).permission.isEmpty())
            entry.insert(QStringLiteral("permission"), m_turn.results.at(i).permission);
        if (!m_turn.results.at(i).url.isEmpty()) {
            entry.insert(QStringLiteral("url"), m_turn.results.at(i).url);
            entry.insert(QStringLiteral("title"), m_turn.results.at(i).title);
        }
        if (!m_turn.results.at(i).document.isEmpty())
            entry.insert(QStringLiteral("document"), m_turn.results.at(i).document);
        if (!m_turn.results.at(i).image.isEmpty())
            entry.insert(QStringLiteral("image"), m_turn.results.at(i).image);
        if (m_turn.results.at(i).offered) {
            const WebFile& file = m_turn.results.at(i).file;
            entry.insert(QStringLiteral("file"), QJsonObject{{QStringLiteral("url"), file.url},
                                                             {QStringLiteral("name"), file.name},
                                                             {QStringLiteral("size"), double(file.size)},
                                                             {QStringLiteral("type"), file.type}});
        }
        // Un archivo ofrecido sabe cuánto texto había ya en la respuesta: la
        // ficha va ahí, como las imágenes («said» de ImageMaker), y lo que el
        // modelo escriba después, debajo.
        if ((m_turn.results.at(i).offered || !m_turn.results.at(i).document.isEmpty()) && !m_turn.said.isEmpty())
            entry.insert(QStringLiteral("lead"), int(m_turn.said.size()));
        // Lo razonado y lo dicho antes de la vuelta van con su primera llamada.
        if (i == 0 && !m_turn.roundThinking.isEmpty())
            entry.insert(QStringLiteral("thinking"), m_turn.roundThinking);
        if (i == 0 && !m_turn.roundSaid.isEmpty())
            entry.insert(QStringLiteral("said"), m_turn.roundSaid);
        round.append(entry);
    }
    m_turn.roundThinking.clear();
    m_turn.roundSaid.clear();
    m_turn.toolMessages = {};
    m_turn.toolRounds.append(round);
    showList(ChatEvent::Type::ToolsUsed, roundUsage(m_turn.toolRounds));
    for (const QJsonValue& message : roundMessages(m_turn.toolRounds, true))
        m_turn.toolMessages.append(message);
    m_turn.calls.clear();
    m_turn.results.clear();
    m_turn.phase = TurnState::Phase::Preparing;
    saveProgress();
    return round;
}

// Parar con herramientas en marcha. Si la de ahora ya está cambiando algo, se
// la deja acabar (o deshacer) y el turno se cierra cuando diga qué hizo; si
// otra de esta vuelta ya cambió algo, se cierra ahora con lo hecho. Ni el
// modelo ni la memoria deben perder qué se borró o se movió. false si en esta
// vuelta no ha cambiado nada: entonces se puede tirar.
bool ChatSession::stopTools() {
    clearPermission();
    ChatTool* current = m_turn.results.size() < m_turn.calls.size()
                            ? m_toolBox.find(m_turn.calls.at(m_turn.results.size()).name)
                            : nullptr;
    const bool changing = current && current->performing();
    for (ChatTool* tool : m_toolBox.all())
        if (tool != current || !changing)
            tool->cancel();
    if (changing) {
        m_turn.stopRequested = true;
        current->wrapUp();
        return true;
    }
    const bool changed = std::any_of(m_turn.results.cbegin(), m_turn.results.cend(), [](const ToolResult& r) {
        return r.permission.value(QLatin1String("allowed")).toBool() && !r.failed;
    });
    if (!changed)
        return false;
    closeStopped();
    return true;
}

// La vuelta parada, con lo que se hizo y, en las llamadas que no llegaron a
// correr, que no se hicieron; y el turno, cerrado como parado.
void ChatSession::closeStopped() {
    while (m_turn.results.size() < m_turn.calls.size()) {
        const ToolCall& call = m_turn.calls.at(m_turn.results.size());
        ToolResult result;
        result.callId = call.id;
        result.name = call.name;
        result.declined = true;
        result.text = QStringLiteral("Not done: the person stopped the reply before this call ran.");
        m_turn.results.append(result);
    }
    closeRound();
    finishTurn(QStringLiteral("cancelled"), {}, false);
}

void ChatSession::toolFinished(const ToolResult& result) {
    if (m_turn.phase != TurnState::Phase::RunningTools || m_turn.results.size() >= m_turn.calls.size() ||
        result.callId != m_turn.calls.at(m_turn.results.size()).id)
        return;
    m_turn.results.append(result);
    m_turn.results.last().text = defuseMarks(result.text, modelMarks());
    if (!m_turn.permissionAnswer.isEmpty()) {
        m_turn.results.last().permission = m_turn.permissionAnswer;
        m_turn.permissionAnswer = {};
    }
    if (m_turn.results.last().ms <= 0 && m_turn.toolClock.isValid())
        m_turn.results.last().ms = qMax<qint64>(1, m_turn.toolClock.elapsed());
    m_turn.toolClock.start();
    {
        ChatEvent finished;
        finished.type = ChatEvent::Type::ToolFinished;
        finished.name = m_turn.calls.at(m_turn.results.size() - 1).name;
        finished.ms = m_turn.results.last().ms;
        finished.failed = result.failed;
        tellTurn(finished);
    }
    if (!result.url.isEmpty()) {
        m_turn.sources.append(sourceLabel(result.title, result.url));
        showList(ChatEvent::Type::Sources, m_turn.sources);
    }
    // Cuánto texto había ya en la respuesta: la ficha va detrás (roundFiles).
    const auto placed = [this](QVariantMap label) {
        if (!m_turn.said.isEmpty())
            label.insert(QStringLiteral("said"), int(m_turn.said.size()));
        return label;
    };
    if (!result.document.isEmpty()) {
        const QVariantMap label = placed(documentLabel(result.document));
        const bool repeated = std::any_of(m_turn.files.cbegin(), m_turn.files.cend(), [&](const QVariant& f) {
            return f.toMap().value(QStringLiteral("url")) == label.value(QStringLiteral("url"));
        });
        if (!repeated) {
            m_turn.files.append(label);
            showList(ChatEvent::Type::Files, m_turn.files);
        }
    }
    if (result.offered) {
        const QVariantMap label = placed(fileLabel(QJsonObject{{QStringLiteral("url"), result.file.url},
                                                               {QStringLiteral("name"), result.file.name},
                                                               {QStringLiteral("size"), double(result.file.size)},
                                                               {QStringLiteral("type"), result.file.type}}));
        const bool repeated = std::any_of(m_turn.files.cbegin(), m_turn.files.cend(), [&](const QVariant& f) {
            return f.toMap().value(QStringLiteral("url")) == label.value(QStringLiteral("url"));
        });
        if (!repeated) {
            m_turn.files.append(label);
            showList(ChatEvent::Type::Files, m_turn.files);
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
    for (const ToolResult& result : m_turn.results)
        pending += result.text.size();
    const int free = contextLength() - m_contextUsed - headroom() - int(pending / 3);
    return qMax(0, free / 2 * 3);
}

}
