// ChatSession: el turno de la persona. Desde que se envía el mensaje hasta que
// la respuesta queda en la conversación: el prompt, los tramos de una respuesta
// larga, el recorte cuando no cabe y el cierre.
#include "hexcore/chat_session.hpp"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

#include <utility>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "desk_tool.hpp"
#include "plan_tool.hpp"
#include "hexcore/document.hpp"
#include "hexcore/image.hpp"
#include "hexcore/system_prompt.hpp"
#include "hexcore/thinking.hpp"
#include "hexcore/turn_prompt.hpp"

namespace hexcore {

using namespace detail;

namespace {
// Una respuesta que llega al tope de un tramo se sigue sola, hasta este número de tramos.
const int kMaxBlocks = 4;
// Si el tramo se corta a media llamada a una herramienta, se sigue hasta
// cerrarla con este otro tope: una reescritura larga no cabe en 4 tramos, y
// una llamada a medias no sirve de nada (2026-12-21).
const int kMaxCallBlocks = 24;
}

void ChatSession::send(const QString& text, const QStringList& images, const QStringList& documents, bool web) {
    const QString trimmed = text.trimmed();
    if (m_state != State::Ready || (trimmed.isEmpty() && images.isEmpty() && documents.isEmpty()))
        return;
    // Sin haberlo cargado nunca no se sabe su contexto ni si ve imágenes: se
    // carga y el mensaje sale entonces (`engineReady`).
    if (!m_engine.known()) {
        m_heldSend = HeldSend{text, images, documents, web};
        wake();
        return;
    }
    m_background.drop(true);
    if (!images.isEmpty() && !vision())
        return;
    // Con almacén cada imagen se copia a él: el mensaje no depende de que el
    // fichero original siga en su sitio.
    QStringList pictures, stored;
    for (const QString& image : images) {
        QString picture = localPath(image);
        const QString name = persistent() ? m_store->importImage(picture) : QString();
        if (!name.isEmpty()) {
            stored.append(name);
            picture = m_store->imagePath(name);
        }
        pictures.append(picture);
    }
    // A cada documento se le saca el texto ahora: es lo que se envía y lo que se
    // guarda. Entre todos no pasan de medio contexto (a unos tres caracteres por
    // token); lo que sobre se corta, y se dice dentro del propio texto.
    QJsonArray papers;
    QList<StoredDocument> storedPapers;
    QString unreadable;
    qsizetype room = documentRoom();
    for (const QString& path : documents) {
        Document document;
        QString why;
        if (!loadDocument(localPath(path), &document, &why)) {
            if (unreadable.isEmpty())
                unreadable = QStringLiteral("%1: %2").arg(document.name, why);
            papers.append(documentEntry(document.name, {}, false));
            continue;
        }
        const QString whole = defuseMarks(document.text, modelMarks());
        const qsizetype given = qMin(room, whole.size());
        const bool truncated = given < whole.size();
        QString text = whole.left(given);
        if (truncated)
            text += QStringLiteral("\n[… the document continues: only the first %1 of %2 characters are included%3]")
                        .arg(given).arg(whole.size())
                        .arg(canUseTools() ? QStringLiteral("; read_document reads the rest") : QString());
        room = qMax(qsizetype(0), room - text.size());
        papers.append(documentEntry(document.name, text, truncated));
        storedPapers.append({document.name, text, truncated, {}, truncated ? whole : QString()});
    }
    // El turno empieza de cero: nada del anterior llega a este.
    m_turn = {};
    m_turn.phase = TurnState::Phase::Preparing;
    m_turn.user = chatMessage(QStringLiteral("user"), trimmed, pictures, papers);
    {
        ChatEvent started;
        started.type = ChatEvent::Type::TurnStarted;
        started.text = trimmed;
        started.images = pictures;
        started.documents = documentLabels(papers);
        tell(started);
    }
    // En el agente, como poco lo que pide el modelo (su perfil).
    m_turn.level = !canThink() ? 0 : agent() ? m_agentProfile.thinkingLevel(m_thinkingLevel) : m_thinkingLevel;
    resetTools();
    if (unreadable.isEmpty())
        for (const StoredDocument& document : std::as_const(storedPapers))
            keepDocument(document);
    chooseTools(web);
    // El índice de la mesa, mirando antes los ficheros: pueden haber cambiado fuera.
    if (m_toolBox.isActive(m_deskTool)) {
        m_desk.refresh();
        m_turn.context = m_desk.overview(qBound(800, contextLength() * 3 / 8, 6000));
    }
    if (persistent()) {
        // La conversación se crea en disco con su primer mensaje, no antes.
        if (m_conversation == 0) {
            m_conversation = m_store->createConversation(
                titleFor(!trimmed.isEmpty() ? trimmed
                         : !papers.isEmpty() ? papers.first()[QLatin1String("name")].toString()
                                             : tr("Image")),
                architecture(), m_mode, agent() ? m_agent.chosen() : QStringList());
            // Lo que ya se había puesto en la mesa es de esta conversación.
            m_desk.attach(m_conversation);
            emit conversationChanged();
        }
        // Los dos, fuera del contexto y con la respuesta «interrumpida» hasta
        // que haya algo que mandarle al modelo: si Hex muere a media
        // respuesta, al reabrir no se le manda una respuesta vacía.
        m_turn.userMessage = m_store->appendMessage(m_conversation, QStringLiteral("user"), trimmed, stored,
                                                    storedPapers, {}, false);
        ChatEvent saved;
        saved.type = ChatEvent::Type::UserStored;
        saved.id = m_turn.userMessage;
        tell(saved);
        m_turn.answerMessage = m_store->appendMessage(m_conversation, QStringLiteral("assistant"), {}, {}, {},
                                                      QStringLiteral("interrupted"), false);
        // Si no entraron, se conversa igual y la pantalla lo dice.
        setSaveError(m_store->takeWriteError());
        reloadConversations();
    }
    // Un documento que no se pudo leer: el mensaje se queda en pantalla con el
    // porqué y no se le envía al modelo.
    if (!unreadable.isEmpty()) {
        tellFinished(unreadable);
        saveTurn({}, unreadable, false);
        m_turn = {};
        return;
    }
    // Mejor recortar antes que quedarse sin sitio a media respuesta: lo que ya
    // hay más lo que traen los documentos.
    if (m_contextUsed + int(documentChars(m_turn.user) / 3) + headroom() > contextLength())
        if (dropOldest())
            chooseTools(web);   // con ellos se puede haber ido un documento
    dispatchTurn();
}

// El turno en curso se deja sin enviar al modelo, con el porqué.
void ChatSession::abandonTurn(const QString& why) {
    dropAttachments();
    resetTools();
    showActivity({});
    tellFinished(why);
    saveTurn({}, why, false);
    m_turn = {};
    if (m_state == State::Generating)
        setState(State::Ready);
}

// El sitio que conviene tener libre antes de pedir un tramo de respuesta.
int ChatSession::headroom() const {
    return qMin(contextLength() / 2, m_blockTokens + 512);
}

// El bucle del turno. El motor acabó un tramo (`reason`: por qué; `visible`: lo
// generado) y aquí se decide qué toca, por este orden; cada paso que sigue el
// turno vuelve a pedir un tramo con `dispatchTurn`, que acaba otra vez aquí:
//   1. escribió llamadas a herramientas: se ejecutan (`RunningTools`) y, con
//      sus resultados en el prompt, él sigue;
//   2. dijo que la imagen estaba hecha sin llamar a create_image: se le avisa
//      y repite, una vez por turno;
//   3. en el agente, acabó con pasos de su plan sin hacer: se le devuelve el
//      turno para que siga, unas pocas veces por mensaje;
//   3b. tras usar herramientas acabó sin decir nada: se le pide que conteste,
//      una vez por turno;
//   4. la respuesta se cortó por longitud o por contexto: se sigue donde iba;
//   5. si no, es la respuesta y el turno se cierra.
void ChatSession::blockCompleted(const QString& stopped, const QString& visible) {
    m_turn.phase = TurnState::Phase::Preparing;
    // Cortado por Hex porque la respuesta ya había acabado: es un final normal.
    const QString reason = m_turn.endedEarly && !m_turn.stopRequested && stopped == QLatin1String("cancelled")
                               ? QStringLiteral("eos") : stopped;
    m_turn.endedEarly = false;
    if (turnTools() && takeToolCalls(reason, visible))
        return;
    if (turnTools() && nudgeForImage(reason, visible))
        return;
    const bool cut = reason == QLatin1String("max_tokens");
    if (turnTools() && !cut && continuePlan(reason, visible))
        return;
    if (turnTools() && nudgeForAnswer(reason, visible))
        return;
    if (continueAnswer(reason, visible))
        return;
    // Cortado por largo y sin poder seguir (se le fue en razonar, por ejemplo)
    // con el plan a medias: se le devuelve el turno para que actúe.
    if (turnTools() && cut && continuePlan(reason, visible))
        return;
    const bool normal = reason == QLatin1String("eos") || reason == QLatin1String("stop");
    finishTurn(normal ? QString() : reason, visible, false);
}

// Una respuesta cortada se sigue sola: se reenvía el mismo prompt con lo que el
// modelo llevaba dicho detrás, sin cerrar su turno, y él continúa donde estaba.
// Si se cortó por el tope de longitud, el motor conserva todo y solo genera; si
// fue porque el contexto se llenó (o está a punto), antes se sueltan los turnos
// más antiguos y el motor reprocesa lo que queda, una sola vez por respuesta.
// Devuelve false si no hay cómo seguir: la respuesta se queda como está, con su nota.
bool ChatSession::continueAnswer(const QString& reason, const QString& visible) {
    const bool full = reason == QLatin1String("context_full");
    // Lleno antes de escribir nada visible (solo empezaba a razonar): se hace
    // sitio y se repite el mismo turno, como cuando no cabe al pedirlo.
    if (full && visible.isEmpty() && m_engine.usesTemplate() && !m_turn.stopRequested && !m_turn.rebuilt &&
        makeRoom()) {
        m_turn.rebuilt = true;
        dispatchTurn();
        return true;
    }
    const int most = turnTools() && !openCall(m_turn.answerPrefix + visible).isEmpty() ? kMaxCallBlocks : kMaxBlocks;
    if (!m_engine.usesTemplate() || m_turn.stopRequested || visible.isEmpty() ||
        (!full && reason != QLatin1String("max_tokens")) || m_turn.blocks >= most)
        return false;
    const bool needsRoom = full || m_contextUsed + headroom() > contextLength();
    m_turn.answerPrefix += visible;
    if (needsRoom && (m_turn.rebuilt || !makeRoom())) {
        m_turn.answerPrefix.chop(visible.size());
        return false;
    }
    if (needsRoom)
        m_turn.rebuilt = true;
    else
        m_engineImages = imagesIn(m_history) + imagesIn({m_turn.user});   // ya las tiene todas
    ++m_turn.blocks;
    dispatchTurn();
    return true;
}

// Pone en pantalla lo generado hasta ahora, con el razonamiento aparte.
void ChatSession::showAnswer(const QString& raw, bool final) {
    const ModelInfo& model = m_runtime.model();
    const ThinkingSplit parts = splitThinking(raw, model.thinkOpen, model.thinkClose, m_turn.startsOpen, final);
    QString answer = parts.answer;
    QString thinking = parts.thinking;
    // El modelo va a contestar otra vez tras una marca de cierre suelta: se le
    // corta, que lo que escriba ya no se va a enseñar.
    if (parts.ended && !final && !m_turn.endedEarly && !m_turn.stopRequested) {
        m_turn.endedEarly = true;
        m_runtime.cancel(m_turn.id);
    }
    if (turnTools()) {
        // Las llamadas a herramientas no se enseñan: mientras escribe una, se
        // dice qué está haciendo.
        const ToolCallScan scan = scanToolCalls(answer, model.tools, final);
        answer = final ? scan.text.trimmed() : scan.text;
        if (!m_turn.thinking.isEmpty())
            thinking = m_turn.thinking + (thinking.isEmpty() ? QString() : QStringLiteral("\n\n") + thinking);
        // Un documento largo tarda en escribirse: que se vea qué está haciendo.
        // Se sabe de qué herramienta es cuando asoma su nombre; hasta entonces,
        // la primera del mensaje.
        if (scan.open) {
            const ToolActivity activity = m_toolBox.writing(parts.answer);
            showActivity(activity.text, activity.kind);
        }
        // Lo que hacía se quita cuando ya escribe la respuesta, no al razonar:
        // entre una vuelta y otra, quitarlo y volverlo a poner hacía saltar la
        // burbuja arriba y abajo con cada llamada (2026-12-12).
        else if (!answer.trimmed().isEmpty() || (m_turn.toolRounds.isEmpty() && !parts.thinking.isEmpty()))
            showActivity({});
    } else if (!raw.isEmpty()) {
        showActivity({});
    }
    showThinking(thinking);
    // Detrás de lo que dijo antes de llamar a herramientas, si dijo algo.
    showText(withSaid(answer));
}

void ChatSession::dispatchTurn() {
    // El motor se soltó por falta de uso (o se está soltando): se vuelve a
    // cargar y el turno sale cuando esté listo.
    if (m_engine.asleep() || m_engine.unloading()) {
        setWakeTurn(true);
        setState(State::Loading);
        m_engine.wake();
        return;
    }
    m_turn.rawBlock.clear();
    m_turn.startsOpen = false;
    QJsonObject generation = turnGeneration(m_turn.level, contextLength(), m_blockTokens, turnTemperature(),
                                            m_turn.thinkingSpent);
    const auto reject = [this](const QString& why) {
        dropAttachments();
        if (!m_turn.answerPrefix.isEmpty()) {
            // A media respuesta: se conserva lo que ya había dicho.
            finishTurn(why, {}, true);
            return;
        }
        abandonTurn(why);
    };
    const auto upload = [this](const QString& path, QString* why) {
        RgbImage image;
        if (!loadRgbImage(path, &image, why))
            return false;
        m_attachments.append(m_runtime.sendImage(image.pixels, image.width, image.height, image.stride));
        return true;
    };
    // La memoria se pide una vez por conversación y se congela (ver MemoryHooks).
    if (!m_memoryFrozen) {
        memory::MemoryHooks* memory = turnMemory();
        m_memoryBlock = memory && m_engine.usesTemplate() ? memory->contextFor(m_conversation, contextLength()) : QString();
        m_memoryNote = memory && m_engine.usesTemplate() ? memory->closingNote() : QString();
        m_personalityBlock = m_engine.usesTemplate() ? m_personality : QString();
        m_memoryFrozen = true;
    }
    // Las instrucciones de las herramientas y la memoria van al principio del
    // prompt: si cambian (se pone o se quita la web, se reabre la conversación
    // con otra memoria), el motor reprocesa todo, imágenes incluidas.
    const QString system = systemPreamble(
        m_personalityBlock, m_memoryBlock, turnTools() ? toolInstructions(m_toolBox.instructions()) : QString(),
        m_memoryNote);
    if (m_engine.usesTemplate() && system != m_lastSystem) {
        m_engineImages = 0;
        m_lastSystem = system;
    }
    // Se adjuntan las imágenes que el motor no tiene: con plantilla, las de la
    // conversación que aún no se le han dado (todas, si se acaba de reabrir) y
    // las del mensaje nuevo, en el orden en que aparecen. Si formatea el motor,
    // solo las del mensaje nuevo, que es donde él sabe colocarlas.
    if (m_engine.usesTemplate()) {
        int seen = 0;
        for (int i = 0; i < m_history.size(); ++i) {
            QStringList images = imagesOf(m_history.at(i));
            const qsizetype before = images.size();
            for (qsizetype k = 0; k < images.size();) {
                // Si el fichero ya no está o no se puede leer, ese mensaje se
                // queda sin esa imagen para el modelo y la conversación sigue.
                if (seen++ < m_engineImages || upload(images.at(k), nullptr))
                    ++k;
                else
                    images.removeAt(k);
            }
            if (images.size() != before) {
                const QJsonObject message = m_history.at(i).toObject();
                m_history.replace(i, chatMessage(message.value(QStringLiteral("role")).toString(),
                                                 message.value(QStringLiteral("content")).toString(), images,
                                                 message.value(QStringLiteral("documents")).toArray()));
            }
        }
    }
    int given = imagesIn(m_history);
    for (const QString& image : imagesOf(m_turn.user)) {
        // Al seguir una respuesta cortada el motor ya tiene las del mensaje.
        if (given++ < m_engineImages)
            continue;
        QString why;
        if (!upload(image, &why)) {
            reject(why);
            return;
        }
    }
    QJsonArray payload = forEngine({m_turn.user});
    if (m_engine.usesTemplate()) {
        // El prompt se hace en `buildTurnPrompt` (turn_prompt.hpp) con lo que
        // este turno lleva: sistema, herramientas, conversación, mensaje y vueltas.
        TurnPromptParts parts;
        parts.system = system;
        parts.tools = m_toolBox.declarations();
        parts.history = m_history;
        parts.user = m_turn.user;
        parts.appNote = m_turn.appNote;
        parts.context = m_turn.context;
        parts.toolMessages = m_turn.toolMessages;
        parts.answerPrefix = m_turn.answerPrefix;
        parts.thinkingLevel = m_turn.level;
        parts.thinkingSpent = m_turn.thinkingSpent;
        parts.blockTokens = m_blockTokens;
        parts.temperature = turnTemperature();
        TurnPrompt prompt;
        QString renderError;
        if (!buildTurnPrompt(m_engine.chatTemplate(), m_runtime.model(), parts, &prompt, &renderError)) {
            // La plantilla rechazó esta conversación: se dice, no se envía otra cosa.
            reject(renderError);
            return;
        }
        m_turn.startsOpen = prompt.startsOpen;
        generation = prompt.generation;
        payload = {chatMessage(QStringLiteral("user"), prompt.text)};
    } else if (!m_synced) {
        // El motor no tiene esta conversación (se acaba de reabrir, se recortó o
        // un turno falló): se vacía y se le da entera, con el mensaje nuevo al final.
        // Las imágenes de los mensajes anteriores no van: el motor solo sabe
        // colocar las del mensaje nuevo.
        resetEngine();
        payload = forEngine(m_history);
        payload.append(forEngine({m_turn.user}).first());
    }
    // El resto del muestreo que pide el modelo en el agente. Un motor anterior a
    // 2026.12.12 no lo lee y sigue con el suyo, sin error.
    if (agent()) {
        const QJsonObject sampling = m_agentProfile.sampling();
        for (auto it = sampling.begin(); it != sampling.end(); ++it)
            generation.insert(it.key(), it.value());
    }
    m_turn.id = m_runtime.sendTurn(payload, generation, QStringLiteral("0"), m_attachments);
    m_turn.phase = TurnState::Phase::Generating;
    setState(State::Generating);
}

// Los adjuntos subidos para el turno en curso que el motor no haya consumido.
void ChatSession::dropAttachments() {
    for (const QString& attachment : std::as_const(m_attachments))
        m_runtime.send({{QStringLiteral("type"), QStringLiteral("attachment_drop")},
                        {QStringLiteral("attachment_id"), attachment}});
    m_attachments.clear();
}

// Quita del principio los turnos más antiguos hasta dejar la conversación en la
// mitad del contexto, la misma regla que helios_server. Siguen en pantalla. El
// tamaño de cada turno se estima por sus caracteres, con la proporción que da
// lo que ya hay en el KV. Devuelve false si no queda nada que quitar.
bool ChatSession::dropOldest() {
    const auto chars = [](const QJsonValue& message) {
        // Una imagen ocupa unos cientos de tokens, sea cual sea su texto.
        return message.toObject().value(QStringLiteral("content")).toString().size() + 16 +
               900 * message.toObject().value(QStringLiteral("images")).toArray().size() +
               documentChars(message);
    };
    const auto role = [](const QJsonValue& message) {
        return message.toObject().value(QStringLiteral("role")).toString();
    };
    // Un mensaje de sistema al principio no se toca.
    const int sys = !m_history.isEmpty() && role(m_history.first()) == QLatin1String("system") ? 1 : 0;
    const int old = int(m_history.size()) - sys;
    if (old <= 0)
        return false;
    qsizetype held = 0;
    for (const QJsonValue& message : std::as_const(m_history))
        held += chars(message);
    const double charsPerToken = m_contextUsed > 256 ? double(held) / m_contextUsed : 3.0;
    const double budget = 0.5 * contextLength() * charsPerToken;
    double left = double(held + chars(m_turn.user) + m_turn.answerPrefix.size());
    int count = 0;
    while (count < old && (count == 0 || left > budget))
        left -= chars(m_history.at(sys + count++));
    // Lo que queda empieza por un mensaje de la persona.
    while (count < old && role(m_history.at(sys + count)) != QLatin1String("user"))
        ++count;
    for (int i = 0; i < count; ++i)
        m_history.removeAt(sys);
    m_trimmed += count;
    ++m_compactions;
    m_synced = false;
    // El principio del prompt cambia: el motor reprocesa todo, imágenes incluidas.
    m_engineImages = 0;
    // Ya no se sabe cuánto ocupa lo que queda hasta que el motor lo procese.
    m_contextUsed = 0;
    emit statsChanged();
    return true;
}

bool ChatSession::makeRoom() {
    return dropOldest() || shrinkToolRounds();
}

// Una tarea larga en un solo mensaje (el agente encadenando comandos) llena el
// contexto con lo que devolvieron las herramientas, y no hay turnos antiguos
// que soltar. Se acorta lo que devolvieron las vueltas más antiguas: primero
// todas menos la última, a su principio; si ya lo estaban, también la última,
// más corto. El modelo puede volver a pedirlo. false si no queda qué acortar.
QJsonArray ChatSession::turnToolMessages() const {
    const qsizetype folded = std::min(m_turn.foldedRounds, m_turn.toolRounds.size());
    QJsonArray given;
    for (qsizetype r = folded; r < m_turn.toolRounds.size(); ++r)
        given.append(m_turn.toolRounds.at(r));
    QJsonArray messages = roundMessages(given, true);
    if (folded == 0 || messages.isEmpty())
        return messages;
    // Lo que ya no se le da, en una lista corta delante de lo que queda.
    QStringList done;
    for (qsizetype r = 0; r < folded; ++r)
        for (const QJsonValue& call : m_turn.toolRounds.at(r).toArray()) {
            const QString arguments = QString::fromUtf8(
                QJsonDocument(call[QLatin1String("arguments")].toObject()).toJson(QJsonDocument::Compact));
            done.append(QStringLiteral("- %1 %2").arg(call[QLatin1String("name")].toString(), arguments.left(120)));
        }
    const qsizetype calls = done.size();
    if (done.size() > 40)
        done = done.mid(done.size() - 40);
    QString note = QStringLiteral("[The app removed my first %1 tool calls of this task to make room in the context; "
                                  "their results are gone. The last ones were:\n%2")
                       .arg(calls)
                       .arg(done.join(QLatin1Char('\n')));
    if (m_planTool && m_planTool->unfinished())
        note += QStringLiteral("\nSteps of my plan still to do:\n") + m_planTool->remaining();
    note += QStringLiteral("]");
    QJsonObject first = messages.at(0).toObject();
    const QString said = first.value(QStringLiteral("content")).toString();
    first.insert(QStringLiteral("content"), said.isEmpty() ? note : note + QStringLiteral("\n\n") + said);
    messages.replace(0, first);
    return messages;
}

bool ChatSession::shrinkToolRounds() {
    const QString cut = QStringLiteral(
        "\n[… the rest was cut by the app to make room in the context. Run it again if you still need it.]");
    const auto shrink = [&](qsizetype rounds, int keep) {
        bool shrunk = false;
        for (qsizetype r = 0; r < rounds; ++r) {
            QJsonArray round = m_turn.toolRounds.at(r).toArray();
            for (qsizetype i = 0; i < round.size(); ++i) {
                QJsonObject entry = round.at(i).toObject();
                const QString result = entry.value(QStringLiteral("result")).toString();
                if (result.size() <= keep + cut.size() + 100)
                    continue;
                entry.insert(QStringLiteral("result"), result.left(keep) + cut);
                round.replace(i, entry);
                shrunk = true;
            }
            m_turn.toolRounds.replace(r, round);
        }
        return shrunk;
    };
    // Ni recortadas caben: la primera mitad de las vueltas deja de dársele
    // (queda una lista de lo que hizo y el plan); siempre le quedan las dos
    // últimas. Se guardan enteras igual.
    const qsizetype given = m_turn.toolRounds.size() - m_turn.foldedRounds;
    if (!shrink(m_turn.toolRounds.size() - 1, 600) && !shrink(m_turn.toolRounds.size(), 200)) {
        if (given <= 2)
            return false;
        m_turn.foldedRounds += given / 2;
    }
    m_turn.toolMessages = turnToolMessages();
    ++m_compactions;
    m_synced = false;
    m_engineImages = 0;
    m_contextUsed = 0;
    emit statsChanged();
    return true;
}

void ChatSession::stop() {
    if (!busy() || m_turn.stopRequested)
        return;
    // El mensaje espera a que el motor despierte y aún no ha salido: se deja
    // sin enviar. El motor acaba de cargar y queda listo.
    if (takeWakeTurn()) {
        abandonTurn(QStringLiteral("cancelled"));
        return;
    }
    // Creando una imagen: se cancela si ya está en el motor; si no, se deja de
    // hacer en cuanto se pueda. El modelo de texto vuelve igualmente.
    if (imageBusy()) {
        m_turn.stopRequested = true;
        m_images.cancel();
        return;
    }
    // Ejecutando herramientas: no hay nada en el motor que cortar.
    if (m_turn.phase == TurnState::Phase::RunningTools && stopTools())
        return;
    if (m_turn.phase == TurnState::Phase::RunningTools) {
        // Nada de esta vuelta cambió el equipo: se pierde, y lo de las
        // anteriores, si las hubo, se conserva.
        m_turn.phase = TurnState::Phase::Preparing;
        m_turn.calls.clear();
        m_turn.results.clear();
        if (m_turn.toolRounds.isEmpty())
            abandonTurn(QStringLiteral("cancelled"));
        else
            finishTurn(QStringLiteral("cancelled"), {}, false);
        return;
    }
    m_turn.stopRequested = true;
    // Si el turno aún no está activo el motor lo rechaza; se repite en `turnStarted`.
    m_runtime.cancel(m_turn.id);
}

// El fichero de la mesa del que habla `call`: el primero que se nombra.
QString ChatSession::deskFileIn(const QString& call) const {
    QString first;
    qsizetype at = -1;
    for (const QString& path : m_desk.files()) {
        const QString name = m_desk.label(path);
        const qsizetype found = call.indexOf(name);
        if (found >= 0 && (at < 0 || found < at)) {
            first = name;
            at = found;
        }
    }
    return first;
}

void ChatSession::finishTurn(const QString& note, const QString& lastBlock, bool failed) {
    // Lo generado, tal cual; a la conversación va solo la respuesta, sin el
    // razonamiento: es lo que las plantillas esperan de un turno anterior.
    // El motor murió mientras se buscaba: lo pendiente de la web ya no se espera.
    m_agent.clearPermission();
    for (ChatTool* tool : m_toolBox.all())
        tool->cancel();
    m_turn.phase = TurnState::Phase::Preparing;
    showActivity({});
    const QString raw = std::exchange(m_turn.answerPrefix, {}) + lastBlock;
    const ModelInfo& model = m_runtime.model();
    QString answer = splitThinking(raw, model.thinkOpen, model.thinkClose, m_turn.startsOpen, true).answer;
    QString why = note;
    // Se cortó a media llamada y no se pudo seguir: la llamada no se hizo, y
    // se dice, a la persona y al modelo, en vez de dejar el mensaje vacío.
    QString cutNote;
    if (turnTools() && (note == QLatin1String("max_tokens") || note == QLatin1String("context_full"))) {
        const QString call = openCall(raw);
        if (!call.isEmpty()) {
            const QString file = deskFileIn(call);
            why = file.isEmpty() ? tr("The model was cut while it was writing a tool call, so the call was not made.")
                                 : tr("The change to %1 was cut before it was finished, so it was not applied.")
                                       .arg(file);
            cutNote = QStringLiteral("(Note from the app: your last tool call was cut by the length limit before "
                                     "you finished writing it, so it was not made. Do a long change in smaller "
                                     "pieces.)");
        }
    }
    if (turnTools()) {
        const ToolCallScan scan = scanToolCalls(answer, model.tools, true);
        answer = scan.text.trimmed();
        // Quiso usar una herramienta y escribió mal la llamada: que se sepa por
        // qué no hay respuesta.
        if (answer.isEmpty() && scan.unreadable > 0 && why.isEmpty())
            why = tr("The model tried to use a tool but wrote the call wrong.");
        // Lo que dijo antes de sus llamadas forma parte de la respuesta.
        answer = withSaid(answer);
    }
    if (!raw.isEmpty())
        showAnswer(raw, true);
    tellFinished(why);
    // Si el motor no llegó a procesar nada, ese mensaje no forma parte de la
    // conversación que tiene en el KV. Una respuesta cortada sí: la conserva,
    // y también las vueltas de herramientas que terminaron.
    const bool accepted = !(failed && raw.isEmpty() && m_turn.toolRounds.isEmpty());
    if (accepted) {
        m_history.append(m_turn.user);
        // Al historial, sin lo razonado: solo valía durante el mensaje.
        for (const QJsonValue& message : roundMessages(m_turn.toolRounds))
            m_history.append(message);
        m_history.append(chatMessage(QStringLiteral("assistant"),
                                     cutNote.isEmpty() ? answer
                                                       : (answer.isEmpty() ? cutNote : answer + QStringLiteral("\n\n") + cutNote)));
        // Las imágenes de la conversación, el motor las tiene desde ahora.
        if (m_engine.usesTemplate() && !failed)
            m_engineImages = imagesIn(m_history);
    }
    // Tras un fallo no se sabe qué quedó en el KV: el turno siguiente lo rehace.
    if (!m_engine.usesTemplate())
        m_synced = !failed;
    const qint64 userMessage = m_turn.userMessage;
    saveTurn(accepted ? answer : m_turn.shownText, why, accepted);
    // La memoria se entera del turno ya guardado; solo encola.
    if (turnMemory() && accepted && persistent() && userMessage != 0)
        m_memory->turnSaved(m_conversation, userMessage);
    resetTools();
    m_turn = {};
    if (m_state == State::Generating)
        setState(State::Ready);
}

}
