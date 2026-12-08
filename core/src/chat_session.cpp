// ChatSession: el constructor (lo que escucha del motor de texto), el ciclo de
// vida del motor (arrancar, reiniciar, soltar) y los turnos de fondo. El turno
// de la persona, las herramientas, las imágenes y las conversaciones guardadas
// van en chat_session_turn.cpp, _tools.cpp, _images.cpp y _store.cpp.
#include "hexcore/chat_session.hpp"

#include <limits>
#include <utility>

#include "builtin_tools.hpp"
#include "hexcore/thinking.hpp"

namespace hexcore {

ChatSession::ChatSession(QObject* parent) : QObject(parent) {
    m_idleTimer.setSingleShot(true);
    connect(&m_idleTimer, &QTimer::timeout, this, &ChatSession::unload);
    // Las herramientas, en el orden en que se le declaran y se le explican.
    m_documentTool = new detail::DocumentTool(this);
    m_imageTool = new detail::ImageTool([this](const ToolCall& call) { return beginImage(call); }, this);
    for (ChatTool* tool : {static_cast<ChatTool*>(&m_webTools), m_documentTool, m_imageTool}) {
        m_toolBox.add(tool);
        connect(tool, &ChatTool::finished, this, &ChatSession::toolFinished);
    }
    // Si se puede ofrecer la web depende también del modelo cargado.
    connect(this, &ChatSession::modelChanged, this, &ChatSession::webChanged);
    connect(&m_runtime, &RuntimeClient::ready, this, [this] {
        if (m_runtime.model().chatTemplateBytes == 0) {
            becomeReady(false, QStringLiteral("el HNF no trae plantilla"));
        } else if (!m_runtime.model().announcesTokens) {
            becomeReady(false, QStringLiteral("el motor no anuncia los tokens de la plantilla (es anterior a ese cambio)"));
        } else {
            // Aún no está listo para conversar: falta la plantilla.
            m_templateRequest = m_runtime.requestChatTemplate();
            emit modelChanged();
        }
    });
    connect(&m_runtime, &RuntimeClient::chatTemplateReceived, this,
            [this](const QString& id, const QString& source) {
        if (id != m_templateRequest)
            return;
        m_templateRequest.clear();
        QString error;
        const bool ok = m_template.load(source, &error);
        becomeReady(ok, ok ? QString() : QStringLiteral("la plantilla del HNF no se pudo interpretar: ") + error);
    });
    connect(&m_runtime, &RuntimeClient::failed, this, [this](const QString& reason) {
        // El motor que se está cerrando para lanzar otro, o para soltar la
        // memoria, no cuenta como fallo.
        if (m_restarting || m_unloading || m_imagePhase == ImagePhase::Parking)
            return;
        setState(State::Failed, reason);
        // No volvió a cargar tras una imagen: el turno se cierra con el porqué.
        if (m_imagePhase == ImagePhase::Restoring) {
            m_imagePhase = ImagePhase::None;
            finishTurn(reason, {}, true);
            return;
        }
        // Volvía a cargarse para un mensaje: ese mensaje se queda sin respuesta.
        if (std::exchange(m_wakeTurn, false))
            finishTurn(reason, {}, true);
    });
    connect(&m_runtime, &RuntimeClient::stopped, this, [this] {
        // Cerrado para hacerle sitio al modelo de imagen.
        if (m_imagePhase == ImagePhase::Parking) {
            if (m_stopRequested)
                imageFailed({}, true);
            else if (m_imageRuntime.state() == RuntimeClient::State::Ready)
                sendImageRequest();
            else
                launchImage();
            return;
        }
        if (m_imagePhase == ImagePhase::Restoring && m_state != State::Failed) {
            m_imagePhase = ImagePhase::None;
            setState(State::Failed, tr("The engine stopped."));
            finishTurn(m_error, {}, true);
            return;
        }
        if (std::exchange(m_unloading, false) && !m_restarting) {
            // Si mientras se cerraba llegó un mensaje, se vuelve a cargar ya.
            if (m_wakeTurn)
                launch(m_runtimePath, m_modelPath, m_arguments);
            else
                setAsleep(true);
            return;
        }
        if (m_restarting) {
            m_restarting = false;
            setState(State::Idle);
            start(m_nextRuntime, m_nextModel, m_nextArguments);
            return;
        }
        // Si el motor muere a media respuesta, que no se quede «generando» para siempre.
        if (m_state == State::Idle || m_state == State::Failed)
            return;
        const bool midTurn = m_state == State::Generating;
        setState(State::Failed, tr("The engine stopped."));
        // El turno que estaba en curso se cierra con lo que llegó a decir.
        if (midTurn)
            finishTurn(m_error, m_rawBlock, true);
    });
    connectImageRuntime();
    connect(&m_background, &BackgroundTurns::finished, this, [this](const QString& id, const QString& answer) {
        emit backgroundFinished(id, answer);
        if (backgroundReady())
            emit backgroundAvailable();
    });
    connect(&m_background, &BackgroundTurns::failed, this, &ChatSession::backgroundFailed);
    connect(&m_runtime, &RuntimeClient::turnStarted, this, [this](const QString& id) {
        // La cancelación solo vale sobre el turno activo: si se pidió antes de
        // que el motor lo activara, se envía ahora.
        if (id == m_turnId && m_stopRequested)
            m_runtime.cancel(id);
    });
    connect(&m_runtime, &RuntimeClient::textDelta, this, [this](const QString& id, const QString& text) {
        if (id != m_turnId)
            return;
        m_rawBlock += text;
        showAnswer(m_answerPrefix + m_rawBlock, false);
    });
    connect(&m_runtime, &RuntimeClient::turnCompleted, this,
            [this](const QString& id, const QJsonObject& event) {
        if (id != m_turnId)
            return;
        dropAttachments();
        m_contextUsed = event.value(QStringLiteral("model_state")).toObject()
                            .value(QStringLiteral("cache_position")).toInt();
        m_tokensPerSecond = event.value(QStringLiteral("timings")).toObject()
                                .value(QStringLiteral("tokens_per_second")).toDouble();
        m_lastPrefillReused = event.value(QStringLiteral("usage")).toObject()
                                  .value(QStringLiteral("prefill_reused")).toInt();
        emit statsChanged();
        const QString reason = event.value(QStringLiteral("finish_reason")).toString();
        const bool normal = reason == QLatin1String("eos") || reason == QLatin1String("stop");
        const QString visible = event.value(QStringLiteral("visible_text")).toString();
        // Si ha escrito llamadas a herramientas, se ejecutan y él sigue después.
        if (turnTools() && takeToolCalls(reason, visible))
            return;
        if (turnTools() && nudgeForImage(reason, visible))
            return;
        if (turnTools() && nudgeForAnswer(reason, visible))
            return;
        if (!continueAnswer(reason, visible))
            finishTurn(normal ? QString() : reason, visible, false);
    });
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject& event) {
        if (id == m_templateRequest) {
            m_templateRequest.clear();
            becomeReady(false, message.isEmpty() ? code : message);
        } else if (id == m_turnId) {
            dropAttachments();
            // La cuenta de imágenes que el motor tiene no era la buena: se vacía y
            // se le dan todas otra vez. Una sola vez por mensaje.
            if (code == QLatin1String("image_marker_mismatch") && m_useTemplate && !m_stopRequested &&
                !m_imagesRetried) {
                m_imagesRetried = true;
                resetEngine();
                m_engineImages = 0;
                dispatchTurn();
                return;
            }
            // No cabía: se sueltan los turnos más antiguos y se repite el mismo turno.
            if (code == QLatin1String("context_full") && !m_stopRequested && dropOldest()) {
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
    if (m_state != State::Idle && m_state != State::Failed)
        return;
    launch(runtimePath, modelPath, extraArguments);
}

void ChatSession::launch(const QString& runtimePath, const QString& modelPath,
                         const QStringList& extraArguments) {
    m_runtimePath = runtimePath;
    m_modelPath = modelPath;
    m_arguments = extraArguments;
    m_background.engineStarted();
    setAsleep(false);
    m_useTemplate = false;
    m_templateNote.clear();
    // Lo que haya en pantalla se conserva: el motor nuevo empieza vacío y el
    // primer turno le lleva la conversación entera.
    m_synced = m_history.isEmpty();
    m_engineImages = 0;
    m_contextUsed = 0;
    setState(State::Loading);
    m_runtime.start(runtimePath, QStringList{QStringLiteral("--model"), modelPath} + extraArguments);
}

void ChatSession::restart(const QString& runtimePath, const QString& modelPath,
                          const QStringList& extraArguments) {
    if (m_state == State::Generating || m_imagePhase != ImagePhase::None)
        return;
    m_background.drop(true);
    m_wakeTurn = false;
    stopImageRuntime();
    if (!m_runtime.running()) {
        m_unloading = false;
        setState(State::Idle);
        start(runtimePath, modelPath, extraArguments);
        return;
    }
    // El nuevo se lanza cuando el anterior haya soltado la memoria.
    m_restarting = true;
    m_nextRuntime = runtimePath;
    m_nextModel = modelPath;
    m_nextArguments = extraArguments;
    setState(State::Loading);
    m_runtime.shutdown();
}

void ChatSession::setThinkingLevel(int level) {
    level = qBound(0, level, 3);
    if (level == m_thinkingLevel)
        return;
    m_thinkingLevel = level;
    emit thinkingLevelChanged();
}

void ChatSession::resetEngine() {
    if (m_asleep || m_unloading)
        return;   // el motor que se cargue empezará vacío
    m_runtime.send({{QStringLiteral("type"), QStringLiteral("reset")},
                    {QStringLiteral("session"), QStringLiteral("0")}});
}

void ChatSession::setState(State state, const QString& error) {
    if (m_state == state && m_error == error)
        return;
    m_state = state;
    m_error = error;
    // El reloj de soltar el modelo corre solo mientras espera listo.
    if (m_state == State::Ready && !m_asleep && m_unloadMs > 0)
        m_idleTimer.start(int(qMin<qint64>(m_unloadMs, std::numeric_limits<int>::max())));
    else
        m_idleTimer.stop();
    emit stateChanged();
    if (backgroundReady())
        emit backgroundAvailable();
}

void ChatSession::setUnloadAfterMs(qint64 ms) {
    m_unloadMs = qMax<qint64>(0, ms);
    if (m_state == State::Ready && !m_asleep && m_unloadMs > 0)
        m_idleTimer.start(int(qMin<qint64>(m_unloadMs, std::numeric_limits<int>::max())));
    else
        m_idleTimer.stop();
}

void ChatSession::setAsleep(bool asleep) {
    if (asleep == m_asleep)
        return;
    m_asleep = asleep;
    emit asleepChanged();
}

// Cierra el motor para soltar la memoria. La sesión sigue en Ready, con la
// conversación y lo que se sabe del modelo; `dispatchTurn` lo vuelve a cargar.
void ChatSession::unload() {
    if (m_state == State::Ready && m_imagePhase == ImagePhase::None)
        stopImageRuntime();
    if (m_state != State::Ready || m_asleep || m_unloading || !m_runtime.running())
        return;
    m_background.drop(true);
    m_unloading = true;
    m_runtime.shutdown();
}

bool ChatSession::backgroundReady() const {
    return m_state == State::Ready && !m_asleep && !m_unloading && m_useTemplate && m_background.idle() &&
           m_imagePhase == ImagePhase::None && m_runtime.state() == RuntimeClient::State::Ready &&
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
    inputs.extra = {{QStringLiteral("enable_thinking"), think}};
    if (think)
        inputs.extra.insert(QStringLiteral("reasoning_effort"), QStringLiteral("low"));
    QString prompt, renderError;
    if (!m_template.render(inputs, &prompt, &renderError))
        return {};
    const bool startsOpen = think && promptOpensThinking(prompt, model.thinkOpen, model.thinkClose);
    return m_background.run(prompt, maxTokens, think ? thinkingTokens : 0, startsOpen, qMin(4096, contextLength()));
}

void ChatSession::becomeReady(bool useTemplate, const QString& note) {
    m_useTemplate = useTemplate;
    m_templateNote = note;
    emit modelChanged();
    // Ha vuelto tras una imagen: el turno sigue donde estaba.
    if (m_imagePhase == ImagePhase::Restoring) {
        m_imagePhase = ImagePhase::None;
        setState(State::Generating);
        deliverImage();
        return;
    }
    setState(State::Ready);
    // Se volvió a cargar para un mensaje: sale ahora.
    if (std::exchange(m_wakeTurn, false))
        dispatchTurn();
}

}
