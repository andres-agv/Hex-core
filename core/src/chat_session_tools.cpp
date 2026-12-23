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
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "document_reader.hpp"
#include "desk_tool.hpp"
#include "hexcore/memory/memory_hooks.hpp"
#include "plan_tool.hpp"
#include "hexcore/document_writer.hpp"
#include "hexcore/thinking.hpp"

namespace hexcore {

using namespace detail;

namespace {
// Llamadas a herramientas que se le atienden al modelo en un mismo mensaje.
const int kMaxToolCalls = 8;
// En modo agente encadenar llamadas es el trabajo: el tope es más alto.
const int kMaxAgentToolCalls = 24;
// Y con un plan de muchos pasos en marcha (bajar, compilar, corregir, probar),
// más aún: lo más antiguo se va soltando del contexto.
const int kMaxPlanToolCalls = 80;
// Las veces por mensaje que se le devuelve el turno por acabar con pasos sin hacer.
const int kMaxPlanNudges = 6;
// Con plan, cuántas llamadas seguidas sin tocarlo antes de recordárselo.
const int kPlanStale = 4;
// Una respuesta así de larga con solo el último paso pendiente es el informe final.
const int kReportChars = 300;
// El contexto mínimo para llevar la ficha de la persona, hacer ZIP y llenar la mesa.
const int kNotesContext = 8192;
// Lo que dio una llamada, para saber si repetirla cambió algo: sin las cifras
// (tiempos, tamaños, números de proceso), que cambian aunque no cambie nada.
QString outcomeOf(const ToolResult& result) {
    static const QRegularExpression digits(QStringLiteral("\\d+"));
    const QString text = QString(result.text).remove(digits);
    return (result.failed ? QStringLiteral("x") : QStringLiteral("o")) + text.left(200) + text.right(400);
}
// Sitio, en caracteres, por debajo del cual se suelta lo más antiguo antes de
// seguir leyendo un documento.
const int kRoomToRead = 4000;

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
    m_weatherTool.setSource(web);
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

QString ChatSession::keepPastedText(const QString& text, const QString& name) {
    // Cada uno en su carpeta y con su número: dos pegados no se pisan ni se
    // confunden cuando el modelo los pide por su nombre.
    ++m_pastedTexts;
    const QString file = m_pastedTexts == 1 ? name + QStringLiteral(".txt")
                                            : QStringLiteral("%1 %2.txt").arg(name).arg(m_pastedTexts);
    const QString folder = QStringLiteral("Hex-core/pasted-%1")
                               .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QDir temp(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    if (name.isEmpty() || !temp.mkpath(folder))
        return {};
    QFile out(temp.filePath(folder + QLatin1Char('/') + file));
    const QByteArray bytes = text.toUtf8();
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size())
        return {};
    return out.fileName();
}

int ChatSession::pasteLimit() const {
    // Más que un párrafo largo: un texto así llenaría el chat, y como adjunto
    // se ve en una ficha. Si cabe, al modelo le llega entero igual.
    constexpr int kMost = 500;
    return contextLength() > 0 ? qMin(kMost, contextLength()) : kMost;
}

int ChatSession::documentRoom() const {
    // A unos tres caracteres por token.
    return qMax(2000, contextLength() / 2 * 3);
}

bool ChatSession::readInParts(const QString& path) const {
    static const QStringList plain{QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("log"),
                                   QStringLiteral("csv"), QStringLiteral("json")};
    const QFileInfo file(localPath(path));
    // En bytes: con acentos sobra algo, y es solo un aviso.
    return plain.contains(file.suffix().toLower()) && file.size() > documentRoom();
}

void ChatSession::chooseTools(bool web) {
    QList<ChatTool*> tools;
    if (agent()) {
        // Las del catálogo que la persona eligió para esta conversación y que el
        // perfil del modelo admite; las del chat no entran.
        if (canUseTools()) {
            tools = m_agent.allowed(m_agentProfile);
            // El plan y empaquetar, con cualquier herramienta: sin ninguna no hay
            // pasos que dar ni sabe qué hay en el equipo.
            if (!tools.isEmpty()) {
                m_planTool->setUse(PlanTool::Use::Commands);
                tools.append({m_planTool, m_filePacker});
            }
        }
    } else if (canUseTools()) {
        // Con algo en la mesa de trabajo, sus herramientas y el plan para
        // las tareas de varios pasos sobre sus ficheros. Se quedan aunque se
        // vacíe: las herramientas van al principio del prompt y, si cambian,
        // el motor lo vuelve a leer todo (de 14 a 44 s con un 35B, 2026-12-21).
        m_keepDesk = m_keepDesk || !m_desk.isEmpty();
        if (m_keepDesk) {
            m_planTool->setUse(PlanTool::Use::Documents);
            tools.append({m_planTool, m_deskTool});
        }
        // El tiempo sale a Internet como la web: va con su mismo permiso.
        if (web && webAvailable())
            tools.append({&m_webTools, &m_weatherTool});
        // La ficha de la persona. Se decide al empezar la conversación, con el
        // bloque de memoria; con poco contexto, el sitio es para conversar.
        if (!m_memoryFrozen)
            m_keepNotes = persistent() && m_memory && m_memory->takesNotes() && contextLength() >= kNotesContext;
        if (m_keepNotes)
            tools.append(m_memoryTool);
        tools.append(contextLength() < kNotesContext ? QList<ChatTool*>{m_documentTool}
                                                     : QList<ChatTool*>{m_documentTool, m_zipTool, m_toDeskTool});
        // Con el motor de otro equipo el modelo de imagen es un nombre de
        // fichero de allí: aquí no está, y no hay que buscarlo.
        if (m_imageChat && !m_images.model().isEmpty() &&
            (m_runtime.remote() || QFileInfo::exists(m_images.model())))
            tools.append(m_imageTool);
    }
    // En los dos modos, si de un documento adjunto queda algo que el modelo no
    // tiene delante: no cabía, o se fue con los mensajes más antiguos. Como la
    // mesa, una vez entra se queda.
    m_keepReader = m_keepReader || m_documentReader->hasMore() || (m_documentReader->any() && m_trimmed > 0);
    if (canUseTools() && m_keepReader)
        tools.append(m_documentReader);
    m_toolBox.setActive(tools);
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
    if (m_state != State::Generating)
        m_agent.setChosen(tools);
}

void ChatSession::answerPermission(bool allowed) {
    // Lo que contestó queda con la llamada: en la respuesta sale una línea
    // con el botón que pulsó y sobre qué, también al reabrir. Se apunta antes
    // de decírselo a la herramienta, que puede acabar en el acto.
    QJsonObject record;
    ChatTool* tool = m_agent.answer(allowed, &record);
    if (!tool)
        return;
    m_turn.permissionAnswer = record;
    if (!allowed)
        m_turn.personDeclined = true;
    tool->permit(allowed);
}

void ChatSession::resetTools() {
    m_agent.clearPermission();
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
    // Cortado a media llamada: se sigue escribiendo (continueAnswer); medio
    // texto nuevo no puede acabar en un fichero.
    if (reason == QLatin1String("max_tokens") && !openCall(m_turn.answerPrefix + visible).isEmpty())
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

// La llamada que `raw` deja sin cerrar al final, desde su marca de apertura;
// vacío si no deja ninguna.
QString ChatSession::openCall(const QString& raw) const {
    const ModelInfo& model = m_runtime.model();
    const QString answer = splitThinking(raw, model.thinkOpen, model.thinkClose, m_turn.startsOpen, true).answer;
    if (!scanToolCalls(answer, model.tools, false).open)
        return {};
    return answer.mid(answer.lastIndexOf(model.tools.callOpen));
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

// El modelo lleva un plan en este mensaje: lo ha escrito o puesto al día con
// `update_plan`. Uno de un mensaje anterior que no se ha vuelto a tocar no
// cuenta (la persona puede haber cambiado de tema).
bool ChatSession::planning() const {
    if (!m_toolBox.isActive(m_planTool) || m_planTool->steps().isEmpty())
        return false;
    for (const QString& made : m_turn.callsMade)
        if (made.startsWith(QLatin1String("update_plan ")))
            return true;
    return false;
}

// Con un plan (en el agente o con la mesa) al que le quedan pasos (y ninguno parado por la
// persona), acabó respondiendo en vez de seguir: se le devuelve el turno con
// los pasos que quedan, unas pocas veces por mensaje. Lo que ya dijo se queda en
// pantalla y la respuesta final va detrás. No si la persona paró o dijo que no
// a algo: entonces le toca a ella.
bool ChatSession::continuePlan(const QString& reason, const QString& visible) {
    if (!planning() || !m_planTool->unfinished() || m_turn.personDeclined ||
        m_turn.planNudges >= kMaxPlanNudges || !m_engine.usesTemplate() || m_turn.stopRequested ||
        (reason != QLatin1String("eos") && reason != QLatin1String("stop") && reason != QLatin1String("max_tokens")))
        return false;
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(m_turn.answerPrefix + visible, model.thinkOpen, model.thinkClose,
                                              m_turn.startsOpen, true);
    const QString answer = parts.answer.trimmed();
    // Ha contestado con un informe y solo falta el último paso (contarlo):
    // está hecho. Y si tras recordárselo vuelve a contestar sin usar nada, ya
    // ha decidido.
    const bool reported = m_planTool->onlyLastLeft() && answer.size() >= kReportChars;
    if (!answer.isEmpty() && (reported || m_turn.callsAtNudge == int(m_turn.callsMade.size()))) {
        if (reported) {
            addCard(&m_turn.cards, m_planTool->finishLast(tr("Answered.")));
            showList(ChatEvent::Type::Cards, m_turn.cards);
        }
        return false;
    }
    if (!parts.thinking.isEmpty()) {
        m_turn.thinking += (m_turn.thinking.isEmpty() ? QString() : QStringLiteral("\n\n")) + parts.thinking;
        m_turn.thinkingSpent += int((parts.thinking.size() + 2) / 3);
        showThinking(m_turn.thinking);
    }
    if (!answer.isEmpty()) {
        m_turn.said = withSaid(answer);
        showText(m_turn.said);
    }
    m_turn.callsAtNudge = int(m_turn.callsMade.size());
    ++m_turn.planNudges;
    m_turn.answerNudged = true;
    m_turn.appNote = QStringLiteral(
        "(Note from the app, not from the person: your plan still has steps that are not done:\n%1\nDo not stop "
        "here or ask whether to go on: continue now with the next step using the tools, check its result and update "
        "the plan. If you really cannot go on without the person, mark that step blocked with the reason in "
        "update_plan and then tell them. Keep answering in the person's language.)")
                         .arg(m_planTool->remaining());
    m_turn.answerPrefix.clear();
    m_turn.rawBlock.clear();
    m_turn.blocks = 1;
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
            m_turn.running.clear();
            ToolResult result;
            result.callId = call.id;
            result.name = call.name;
            result.text = why;
            result.failed = true;
            toolFinished(result);
        };
        ChatTool* tool = m_toolBox.find(call.name);
        // Con plan, el más alto; en el agente, con la mesa o creando ficheros, encadenar es el trabajo.
        const int limit = planning()                                         ? kMaxPlanToolCalls
                          : agent() || m_toolBox.isActive(m_deskTool) || (tool && tool->builds()) ? kMaxAgentToolCalls
                                                                             : kMaxToolCalls;
        if (++m_turn.toolCallsMade > limit) {
            refuse(QStringLiteral("Error: the limit of %1 tool calls for this message has been reached. "
                                  "Answer now with what you have.").arg(limit));
            return;
        }
        // La misma llamada con los mismos argumentos daría lo mismo.
        const QString made = call.name + QLatin1Char(' ') +
                             QString::fromUtf8(QJsonDocument(call.arguments).toJson(QJsonDocument::Compact));
        if (m_turn.callsMade.contains(made) && !(tool && tool->repeatable(call))) {
            refuse(QStringLiteral("Error: you already made this same call in this message, and its result is above. "
                                  "Use that result, try something different, or answer now with what you have."));
            return;
        }
        // Las que se pueden repetir (un comando, tras arreglar algo) tampoco
        // una tercera vez si las dos últimas dieron lo mismo: eso es un bucle,
        // seguidas o alternando con otras, y no va a cambiar.
        const QStringList before = m_turn.outcomes.value(made);
        if (before.size() >= 2 && before.at(before.size() - 1) == before.at(before.size() - 2) &&
            call.name != QLatin1String("update_plan")) {
            refuse(QStringLiteral("Error: you already made this exact call several times and it gave the same "
                                  "result each time: it will not give anything new. Read that result: fix its "
                                  "cause, try something different, or, if you cannot go on, mark the step blocked "
                                  "in the plan and tell the person."));
            return;
        }
        m_turn.running = made;
        m_turn.callsMade.append(made);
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
        // Seguir con un documento necesita sitio, y suele ocuparlo su principio:
        // lo más antiguo se va, que para eso se puede volver a leer.
        if (tool == m_documentReader && pageRoom() < kRoomToRead)
            dropOldest();
        ToolContext context;
        context.userText = m_turn.user.value(QLatin1String("content")).toString();
        context.room = pageRoom();
        context.memory = turnMemory();
        context.conversation = m_conversation;
        context.message = m_turn.userMessage;
        tool->run(call, context);
        return;
    }
    const QJsonArray round = closeRound();
    // La mesa se llenó en esta vuelta (`to_desk`): ya puede trabajar en ella.
    if (!agent() && !m_desk.isEmpty() && !m_toolBox.isActive(m_deskTool))
        chooseTools(m_turn.web);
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
        makeRoom();
    dispatchTurn();
}

// La vuelta, terminada: como mensajes para la plantilla y como se guarda.
QJsonArray ChatSession::closeRound() {
    QJsonArray round;
    for (qsizetype i = 0; i < m_turn.calls.size(); ++i) {
        // Lo que la herramienta dejó además del texto, tal cual; lo de la
        // vuelta (nombre, resultado, permiso…) va encima y manda.
        QJsonObject entry = m_turn.results.at(i).extra;
        entry.insert(QStringLiteral("name"), m_turn.calls.at(i).name);
        entry.insert(QStringLiteral("arguments"), m_turn.calls.at(i).arguments);
        entry.insert(QStringLiteral("result"), m_turn.results.at(i).text);
        if (m_turn.results.at(i).ms > 0)
            entry.insert(QStringLiteral("ms"), double(m_turn.results.at(i).ms));
        if (m_turn.results.at(i).failed)
            entry.insert(QStringLiteral("failed"), true);
        if (m_turn.results.at(i).declined)
            entry.insert(QStringLiteral("declined"), true);
        if (!m_turn.results.at(i).permission.isEmpty())
            entry.insert(QStringLiteral("permission"), m_turn.results.at(i).permission);
        // Un archivo ofrecido sabe cuánto texto había ya en la respuesta: la
        // ficha va ahí, como las imágenes («said» de ImageMaker), y lo que el
        // modelo escriba después, debajo.
        if ((entry.contains(QStringLiteral("file")) || entry.contains(QStringLiteral("document"))) && !m_turn.said.isEmpty())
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
    m_turn.toolMessages = turnToolMessages();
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
    m_agent.clearPermission();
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
        return !r.failed && (r.permission.value(QLatin1String("allowed")).toBool() || r.extra.contains(QLatin1String("made")));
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
    if (!m_turn.running.isEmpty())
        m_turn.outcomes[m_turn.running].append(outcomeOf(result));
    m_turn.running.clear();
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
    // Lo que deja además del texto se enseña sin mirar qué herramienta fue.
    const QString url = result.extra.value(QStringLiteral("url")).toString();
    if (!url.isEmpty()) {
        m_turn.sources.append(sourceLabel(result.extra.value(QStringLiteral("title")).toString(), url));
        showList(ChatEvent::Type::Sources, m_turn.sources);
    }
    // Con un plan, la lista avanza con el trabajo: tras unas cuantas llamadas
    // sin tocarlo, el resultado le recuerda que marque lo ya comprobado.
    if (m_turn.calls.at(m_turn.results.size() - 1).name == QLatin1String("update_plan"))
        m_turn.callsSincePlan = 0;
    else if (m_toolBox.isActive(m_planTool) && !planning() && !m_turn.planAsked &&
             m_turn.callsMade.size() >= kPlanStale - 1) {
        // Lleva varias llamadas sin plan: es una tarea de varios pasos.
        m_turn.planAsked = true;
        m_turn.results.last().text +=
            agent() ? QStringLiteral("\n\n(Note from the app: this task takes several steps. Call update_plan now "
                                     "with the steps and how you will check each one, then go on. Before each "
                                     "command, say in one short sentence what you are doing. If a search keeps "
                                     "failing, check the exact name the person wrote.)")
                    : QStringLiteral("\n\n(Note from the app: if this task takes more steps, call update_plan now "
                                     "with the steps and how you will check each one, then go on.)");
    }
    else if (planning() && ++m_turn.callsSincePlan >= kPlanStale) {
        m_turn.callsSincePlan = 0;
        m_turn.results.last().text +=
            QStringLiteral("\n\n(Note from the app: your plan has not been updated for %1 tool calls. Call "
                           "update_plan now: mark as done the steps you already checked, with what you checked, "
                           "and set the step you are on to in_progress.)")
                .arg(kPlanStale);
    }
    // El orden de esta llamada en el mensaje («seq»): con él, un comando y un
    // archivo bajado tras el mismo texto se enseñan en el orden en que pasaron.
    int seq = int(m_turn.results.size());
    for (const QJsonValue& round : std::as_const(m_turn.toolRounds))
        seq += int(round.toArray().size());
    if (result.extra.contains(QStringLiteral("file")) || result.extra.contains(QStringLiteral("document")))
        m_turn.results.last().extra.insert(QStringLiteral("seq"), seq);
    // Un comando ejecutado: se añade a los del turno, que el chat enseña en
    // orden, cada uno tras lo que el modelo llevaba dicho («at»).
    if (QJsonObject command = result.extra.value(QStringLiteral("command")).toObject(); !command.isEmpty()) {
        command.insert(QStringLiteral("at"), int(m_turn.said.size()));
        command.insert(QStringLiteral("seq"), seq);
        m_turn.results.last().extra.insert(QStringLiteral("command"), command);
        m_turn.commands.append(command.toVariantMap());
        showList(ChatEvent::Type::Commands, m_turn.commands);
    }
    // Un archivo ofrecido o un documento creado: su ficha, una vez, detrás de
    // lo que el modelo llevaba dicho (roundFiles).
    QList<QVariantMap> labels;
    if (result.extra.contains(QStringLiteral("document")))
        labels.append(documentLabel(result.extra.value(QStringLiteral("document")).toObject()));
    if (result.extra.contains(QStringLiteral("file")))
        labels.append(fileLabel(result.extra.value(QStringLiteral("file")).toObject()));
    // Lo que hay que enseñar ya: un fichero que el modelo quiere que se vea
    // (`show`) o el documento que acaba de crear.
    if (const QString show = result.extra.value(QStringLiteral("show")).toString(); !show.isEmpty())
        emit showRequested({{QStringLiteral("path"), show}});
    if (const QString page = result.extra.value(QStringLiteral("page")).toString(); !page.isEmpty())
        emit showRequested({{QStringLiteral("page"), page}});
    if (result.extra.contains(QStringLiteral("document")) && !labels.isEmpty())
        emit showRequested({{QStringLiteral("document"), labels.first()}});
    for (QVariantMap label : std::as_const(labels)) {
        if (!m_turn.said.isEmpty())
            label.insert(QStringLiteral("said"), int(m_turn.said.size()));
        label.insert(QStringLiteral("seq"), seq);
        const bool repeated = std::any_of(m_turn.files.cbegin(), m_turn.files.cend(), [&](const QVariant& f) {
            return f.toMap().value(QStringLiteral("url")) == label.value(QStringLiteral("url"));
        });
        if (!repeated) {
            m_turn.files.append(label);
            showList(ChatEvent::Type::Files, m_turn.files);
        }
    }
    // Una tarjeta: encima de la respuesta. La misma otra vez (el mismo sitio y
    // día) sustituye a la de antes.
    const QVariantMap card = result.extra.value(QStringLiteral("card")).toObject().toVariantMap();
    if (!card.isEmpty()) {
        addCard(&m_turn.cards, card);
        showList(ChatEvent::Type::Cards, m_turn.cards);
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
