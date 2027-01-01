// ChatSession: el constructor (lo que escucha del motor de texto), lo que le
// toca a la conversación del ciclo de vida del motor (que lleva EngineHost:
// arrancar, reiniciar, soltar) y los turnos de fondo. El turno
// de la persona, las herramientas, las imágenes y las conversaciones guardadas
// van en chat_session_turn.cpp, _tools.cpp, _images.cpp y _store.cpp.
#include "hexcore/chat_session.hpp"

#include <limits>
#include <utility>

#include "agent_desk.hpp"
#include "builtin_tools.hpp"
#include "conversation_card.hpp"
#include "document_reader.hpp"
#include "desk_intake.hpp"
#include "desk_tool.hpp"
#include "memory_tool.hpp"
#include "recall_tool.hpp"
#include "zip_tool.hpp"
#include "hexcore/file_packer.hpp"
#include "plan_tool.hpp"
#include "hexcore/thinking.hpp"
#include "hexcore/turn_prompt.hpp"

namespace hexcore {

// Una herramienta más: se declara con las demás y se escucha lo que hace.
void ChatSession::plug(ChatTool* tool) {
    m_toolBox.add(tool);
    connect(tool, &ChatTool::finished, this, &ChatSession::toolFinished);
    connect(tool, &ChatTool::activity, this, [this](const ToolActivity& activity) {
        if (m_turn.phase == TurnState::Phase::RunningTools)
            showActivity(activity.text, activity.kind);
    });
    // Va a cambiar algo: se le enseña a la persona y se espera su respuesta.
    connect(tool, &ChatTool::permissionNeeded, this, [this, tool](const ToolPermission& asked) {
        if (m_turn.phase != TurnState::Phase::RunningTools) {
            tool->permit(false);
            return;
        }
        // Lo seguro, con «Aceptar lo seguro», sin preguntar: queda apuntado
        // como aceptado solo.
        if (m_acceptSafe && asked.safe) {
            QJsonObject record{{QStringLiteral("allowed"), true}, {QStringLiteral("automatic"), true}};
            if (!asked.command.isEmpty())
                record.insert(QStringLiteral("command"), asked.command);
            m_turn.permissionAnswer = record;
            tool->permit(true);
            return;
        }
        showActivity(tr("Waiting for your permission…"), QStringLiteral("disk"));
        m_agent.ask(tool, asked);
    });
}

bool ChatSession::addAgentTool(ChatTool* tool) {
    if (!tool || busy())
        return false;
    // Ninguna función suya puede llamarse como una que ya hay.
    for (const QString& name : tool->names())
        if (m_toolBox.find(name))
            return false;
    if (!m_agent.add(tool))
        return false;
    plug(tool);
    // Si se va (se descarga su plugin), deja de estar.
    connect(tool, &QObject::destroyed, this, [this, tool] { removeAgentTool(tool); });
    return true;
}

void ChatSession::removeAgentTool(ChatTool* tool) {
    if (!m_agent.remove(tool))
        return;
    m_toolBox.remove(tool);
    disconnect(tool, nullptr, this, nullptr);
}

ChatSession::ChatSession(QObject* parent) : QObject(parent) {
    m_showTimer.setSingleShot(true);
    m_showTimer.setInterval(33);
    connect(&m_showTimer, &QTimer::timeout, this, [this] {
        if (m_turn.phase == TurnState::Phase::Generating)
            showAnswer(m_turn.answerPrefix + m_turn.rawBlock, false);
    });
    m_idleTimer.setSingleShot(true);
    connect(&m_idleTimer, &QTimer::timeout, this, &ChatSession::unload);
    // Las herramientas, en el orden en que se le declaran y se le explican.
    m_documentTool = new detail::DocumentTool(this);
    m_documentReader = new detail::DocumentReader(this);
    m_imageTool = new detail::ImageTool([this](const ToolCall& call) { return beginImage(call); }, this);
    m_memoryTool = new detail::MemoryTool(this);
    m_recallTool = new detail::RecallTool(this);
    m_planTool = new detail::PlanTool(this);
    m_deskTool = new detail::DeskTool(&m_desk, [this] { return projectName(); }, this);
    m_zipTool = new detail::ZipTool([this] { return detail::worksOf(m_messages, &m_desk); }, this);
    m_toDeskTool = new detail::ToDeskTool(&m_desk, [this] {
        QJsonArray works = detail::worksOf(m_messages, nullptr);
        for (auto zip = m_zips.cbegin(); zip != m_zips.cend(); ++zip)
            works.append(QJsonObject{{QStringLiteral("name"), zip.key()}, {QStringLiteral("zip"), zip.value()}});
        return works;
    }, [this] { return projectName(); }, this);
    m_filePacker = new FilePacker(this);
    m_agentDesk = new detail::AgentDesk(&m_desk, m_planTool, {[this] { return projectName(); },
                                        [this] { return detail::writesSpanish({m_turn.user}); }}, this);
    m_deskTool->setReach([this](const QString& name) { return m_agentDesk->reach(name); });
    for (ChatTool* tool : QList<ChatTool*>{m_planTool, &m_webTools, &m_weatherTool, m_memoryTool, m_recallTool,
                                           m_documentTool, m_zipTool, m_toDeskTool, m_filePacker, m_documentReader, m_deskTool, m_imageTool} + m_agentDesk->tools())
        plug(tool);
    // Detrás, las del catálogo del modo agente: las que trae Hex. Las demás
    // (un plugin) llegan después por `addAgentTool`.
    for (ChatTool* tool : detail::agentTools(this)) {
        m_agent.add(tool, true);
        plug(tool);
    }
    m_agent.chooseReadOnly();
    connect(&m_agent, &AgentToolset::catalogChanged, this, &ChatSession::agentCatalogChanged);
    connect(&m_agent, &AgentToolset::chosenChanged, this, &ChatSession::agentToolsChanged);
    connect(&m_agent, &AgentToolset::permissionChanged, this, &ChatSession::permissionChanged);
    // Si se puede ofrecer la web depende también del modelo cargado.
    connect(this, &ChatSession::modelChanged, this, &ChatSession::webChanged);
    // El motor: lo lleva EngineHost; aquí, lo que le toca a la conversación.
    connect(&m_engine, &EngineHost::modelChanged, this, &ChatSession::modelChanged);
    connect(&m_engine, &EngineHost::asleepChanged, this, &ChatSession::asleepChanged);
    connect(&m_engine, &EngineHost::launching, this, &ChatSession::engineLaunching);
    connect(&m_engine, &EngineHost::ready, this, &ChatSession::engineReady);
    // Cerrado para hacerle sitio al modelo de imagen.
    connect(&m_engine, &EngineHost::released, &m_images, &ImageMaker::roomMade);
    connect(&m_engine, &EngineHost::failed, this, [this](const QString& reason) {
        setState(State::Failed, reason);
        // No volvió a cargar tras una imagen: el turno se cierra con el porqué.
        if (std::exchange(m_restoringText, false)) {
            finishTurn(reason, {}, true);
            return;
        }
        // Volvía a cargarse para un mensaje: ese mensaje se queda sin respuesta.
        if (takeWakeTurn())
            finishTurn(reason, {}, true);
    });
    connect(&m_engine, &EngineHost::stopped, this, [this] {
        if (m_restoringText && m_state != State::Failed) {
            m_restoringText = false;
            setState(State::Failed, tr("The engine stopped."));
            finishTurn(m_error, {}, true);
            return;
        }
        // Si el motor muere a media respuesta, que no se quede «generando» para siempre.
        if (m_state == State::Idle || m_state == State::Failed)
            return;
        const bool midTurn = m_state == State::Generating;
        const bool waking = takeWakeTurn();
        setState(State::Failed, tr("The engine stopped."));
        // El turno que estaba en curso se cierra con lo que llegó a decir; el
        // que esperaba a que despertara, sin respuesta.
        if (midTurn)
            finishTurn(m_error, m_turn.rawBlock, true);
        else if (waking)
            finishTurn(m_error, {}, true);
    });
    connectImages();
    connect(&m_runtime, &RuntimeClient::stopped, this, &ChatSession::checkCard, Qt::QueuedConnection);
    connect(&m_images.runtime(), &RuntimeClient::stopped, this, &ChatSession::checkCard, Qt::QueuedConnection);
    connect(&m_background, &BackgroundTurns::finished, this, [this](const QString& id, const QString& answer) {
        emit backgroundFinished(id, answer);
        if (backgroundReady())
            emit backgroundAvailable();
    });
    connect(&m_background, &BackgroundTurns::failed, this, &ChatSession::backgroundFailed);
    m_cardTurn = new detail::CardTurn(m_runtime, this);
    connect(m_cardTurn, &detail::CardTurn::finished, this, &ChatSession::cardFinished);
    connect(&m_runtime, &RuntimeClient::turnStarted, this, [this](const QString& id) {
        // La cancelación solo vale sobre el turno activo: si se pidió antes de
        // que el motor lo activara, se envía ahora.
        if (id == m_turn.id && m_turn.stopRequested)
            m_runtime.cancel(id);
    });
    connect(&m_runtime, &RuntimeClient::prefillProgress, this, [this](const QString& id, int processed, int total) {
        if (id == m_turn.id)
            showReading(processed, total);
    });
    connect(&m_runtime, &RuntimeClient::textDelta, this, [this](const QString& id, const QString& text) {
        if (id != m_turn.id)
            return;
        m_turn.rawBlock += text;
        if (!m_showTimer.isActive())
            m_showTimer.start();
    });
    connect(&m_runtime, &RuntimeClient::turnCompleted, this,
            [this](const QString& id, const QJsonObject& event) {
        if (id != m_turn.id)
            return;
        // Lo que quedaba por pintar de este tramo, antes de decidir qué sigue.
        if (m_showTimer.isActive()) {
            m_showTimer.stop();
            showAnswer(m_turn.answerPrefix + m_turn.rawBlock, false);
        }
        dropAttachments();
        m_contextUsed = event.value(QStringLiteral("model_state")).toObject()
                            .value(QStringLiteral("cache_position")).toInt();
        m_tokensPerSecond = event.value(QStringLiteral("timings")).toObject()
                                .value(QStringLiteral("tokens_per_second")).toDouble();
        m_lastPrefillReused = event.value(QStringLiteral("usage")).toObject()
                                  .value(QStringLiteral("prefill_reused")).toInt();
        emit statsChanged();
        blockCompleted(event.value(QStringLiteral("finish_reason")).toString(),
                       event.value(QStringLiteral("visible_text")).toString());
    });
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject& event) {
        if (!id.isEmpty() && id == m_turn.id) {
            dropAttachments();
            // La cuenta de imágenes que el motor tiene no era la buena: se vacía y
            // se le dan todas otra vez. Una sola vez por mensaje.
            if (code == QLatin1String("image_marker_mismatch") && m_engine.usesTemplate() && !m_turn.stopRequested &&
                !m_turn.imagesRetried) {
                m_turn.imagesRetried = true;
                resetEngine();
                m_engineImages = 0;
                dispatchTurn();
                return;
            }
            // No cabía: se hace sitio y se repite el mismo turno.
            if (code == QLatin1String("context_full") && !m_turn.stopRequested && makeRoom()) {
                dispatchTurn();
                return;
            }
            finishTurn(message.isEmpty() ? code : message,
                       event.value(QStringLiteral("visible_text")).toString(), true);
        }
    });
}

void ChatSession::start(const QString& runtimePath, const QString& modelPath,
                        const QStringList& extraArguments) {
    if (m_aside)
        return restart(runtimePath, modelPath, extraArguments);
    if (m_state != State::Idle && m_state != State::Failed)
        return;
    m_engine.launch(runtimePath, modelPath, extraArguments);
}

void ChatSession::prepare(const QString& runtimePath, const QString& modelPath,
                          const QStringList& extraArguments) {
    if (m_state != State::Idle && m_state != State::Failed)
        return;
    m_engine.park(runtimePath, modelPath, extraArguments);
    setState(State::Ready);
}

void ChatSession::wake() {
    if (m_aside || m_state != State::Ready || busy() || !(m_engine.asleep() || m_engine.unloading()))
        return;
    setState(State::Loading);
    m_engine.wake();
}

// Se va a lanzar un motor (el primero, otro, o el mismo tras soltarlo o tras
// una imagen). Lo que haya en pantalla se conserva: el motor nuevo empieza
// vacío y el primer turno le lleva la conversación entera.
void ChatSession::engineLaunching() {
    m_background.engineStarted();
    m_cardTurn->drop(false);
    m_synced = m_history.isEmpty();
    m_engineImages = 0;
    m_engineSawImages = false;
    m_contextUsed = 0;
    m_contextGuess = 0;
    setState(State::Loading);
}

void ChatSession::restart(const QString& runtimePath, const QString& modelPath,
                          const QStringList& extraArguments) {
    // Tampoco con un mensaje esperando a que el motor despierte: se quedaría
    // en pantalla sin respuesta y sin cerrar.
    if (busy())
        return;
    if (m_aside) {
        m_nextEngine = NextEngine{runtimePath, modelPath, extraArguments};
        if (m_cardFree)
            parkNext();
        return;
    }
    m_background.drop(true);
    m_cardTurn->drop(true);
    m_images.close();
    // Con uno en marcha, el nuevo se lanza cuando el anterior haya soltado la memoria.
    setState(m_engine.running() ? State::Loading : State::Idle);
    m_engine.restart(runtimePath, modelPath, extraArguments);
}

void ChatSession::setThinkingLevel(int level) {
    level = qBound(0, level, 3);
    if (level == m_thinkingLevel)
        return;
    m_thinkingLevel = level;
    emit thinkingLevelChanged();
}

void ChatSession::resetEngine() {
    m_engineSawImages = false;
    if (m_engine.asleep() || m_engine.unloading())
        return;   // el motor que se cargue empezará vacío
    m_runtime.send({{QStringLiteral("type"), QStringLiteral("reset")},
                    {QStringLiteral("session"), QStringLiteral("0")}});
}

void ChatSession::setWakeTurn(bool on) {
    if (on == m_wakeTurn)
        return;
    m_wakeTurn = on;
    emit waitingChanged();
}

bool ChatSession::takeWakeTurn() {
    const bool was = m_wakeTurn;
    setWakeTurn(false);
    return was;
}

void ChatSession::setState(State state, const QString& error) {
    if (m_state == state && m_error == error)
        return;
    m_state = state;
    m_error = error;
    // Un mensaje guardado hasta la primera carga se pierde si la carga falla.
    if (m_state == State::Failed)
        m_heldSend.reset();
    // El reloj de soltar el modelo corre solo mientras espera listo.
    if (m_state == State::Ready && !m_engine.asleep() && m_unloadMs > 0)
        m_idleTimer.start(int(qMin<qint64>(m_unloadMs, std::numeric_limits<int>::max())));
    else
        m_idleTimer.stop();
    emit stateChanged();
    if (backgroundReady())
        emit backgroundAvailable();
}

void ChatSession::setUnloadAfterMs(qint64 ms) {
    m_unloadMs = qMax<qint64>(0, ms);
    if (m_state == State::Ready && !m_engine.asleep() && m_unloadMs > 0)
        m_idleTimer.start(int(qMin<qint64>(m_unloadMs, std::numeric_limits<int>::max())));
    else
        m_idleTimer.stop();
}

// Cierra el motor para soltar la memoria. La sesión sigue en Ready, con la
// conversación y lo que se sabe del modelo; `dispatchTurn` lo vuelve a cargar.
void ChatSession::unload() {
    if (m_state == State::Ready && !imageBusy())
        m_images.close();
    if (m_state != State::Ready || !m_engine.canUnload())
        return;
    m_background.drop(true);
    m_cardTurn->drop(true);
    m_engine.unload();
}

bool ChatSession::backgroundReady() const {
    return m_state == State::Ready && !m_aside && !m_engine.asleep() && !m_engine.unloading() && m_engine.usesTemplate() && m_background.idle() && !m_cardTurn->running() &&
           !imageBusy() && m_runtime.state() == RuntimeClient::State::Ready &&
           contextLength() > 0;
}

QString ChatSession::runBackground(const QJsonArray& messages, int maxTokens, int thinkingTokens) {
    if (!backgroundReady() || messages.isEmpty())
        return {};
    const ModelInfo& model = m_runtime.model();
    const bool think = thinkingTokens > 0 && model.thinks();
    ChatTemplate::Inputs inputs;
    for (const QJsonValue& message : messages)
        inputs.messages.append(message);
    inputs.bosToken = model.bosToken;
    inputs.eosToken = model.eosToken;
    inputs.extra = thinkingInputs(m_engine.chatTemplate(), model, think ? 1 : 0);
    QString prompt, renderError;
    if (!m_engine.chatTemplate().render(inputs, &prompt, &renderError))
        return {};
    const bool startsOpen = think && promptOpensThinking(prompt, model.thinkOpen, model.thinkClose);
    return m_background.run(prompt, maxTokens, think ? thinkingTokens : 0, startsOpen, qMin(4096, contextLength()));
}

// El modelo está cargado y la plantilla decidida.
void ChatSession::engineReady() {
    // Ha vuelto tras una imagen: el turno sigue donde estaba.
    if (std::exchange(m_restoringText, false)) {
        setState(State::Generating);
        deliverImage();
        return;
    }
    setState(State::Ready);
    // Se volvió a cargar para un mensaje: sale ahora.
    if (takeWakeTurn())
        dispatchTurn();
    // O llegó antes de la primera carga: se manda ahora, sabiendo ya del modelo.
    else if (std::optional<HeldSend> held = std::exchange(m_heldSend, std::nullopt))
        submit(*held);
}

// ---- Lo que pasa en la conversación, contado a quien escuche ----

void ChatSession::tell(const ChatEvent& event) {
    m_messages.apply(event);
    emit chatEvent(event);
}

// Los del turno: sin turno en curso no hay nada que contar.
void ChatSession::tellTurn(const ChatEvent& event) {
    if (m_turn.phase != TurnState::Phase::None)
        tell(event);
}

void ChatSession::showText(const QString& text) {
    if (m_turn.phase == TurnState::Phase::None || text == m_turn.shownText)
        return;
    m_turn.shownText = text;
    ChatEvent event;
    event.type = ChatEvent::Type::Text;
    event.text = text;
    tell(event);
}

void ChatSession::showThinking(const QString& thinking) {
    if (m_turn.phase == TurnState::Phase::None || thinking == m_turn.shownThinking)
        return;
    m_turn.shownThinking = thinking;
    ChatEvent event;
    event.type = ChatEvent::Type::Thinking;
    event.text = thinking;
    tell(event);
}

void ChatSession::showList(ChatEvent::Type type, const QVariantList& items) {
    ChatEvent event;
    event.type = type;
    event.items = items;
    tellTurn(event);
}

void ChatSession::tellFinished(const QString& note) {
    ChatEvent event;
    event.type = ChatEvent::Type::TurnFinished;
    event.note = note;
    tellTurn(event);
}

}
