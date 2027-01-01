// ChatSession: compactar la conversación. Antes de soltar los turnos antiguos, el
// modelo escribe una ficha con lo que hay que recordar de ellos (conversation_card),
// que va desde entonces en el mensaje de sistema, detrás de las instrucciones. Sin
// una ficha válida no se suelta nada. Se pide al acabar una respuesta, con todo aún
// en el KV, y si no dio tiempo, cuando un mensaje ya no cabe.
#include "hexcore/chat_session.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <utility>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "conversation_card.hpp"
#include "desk_tool.hpp"
#include "document_reader.hpp"
#include "hexcore/system_prompt.hpp"
#include "hexcore/turn_prompt.hpp"

namespace hexcore {

using namespace detail;

namespace {
// Con menos contexto no hay sitio para la ficha y la conversación: se sueltan los
// turnos antiguos sin más, como antes.
const int kCardContext = 4096;
// Lo que puede ocupar, y lo que se deja además por lo que se cuenta a ojo.
const int kCardTokens = 2000;
const int kCardMargin = 200;
// Lo lleno que está el contexto cuando se pide al acabar una respuesta.
const double kCardAt = 0.78;
// Un modelo que no deja el razonamiento abierto en el prompt no se puede cerrar
// desde aquí: se le da poco.
const int kCardThinking = 512;
// Las veces que se le pide seguidas.
const int kCardTries = 2;
// Sitio, en caracteres, por debajo del cual se hace sitio antes de seguir leyendo
// un documento.
const int kRoomToRead = 4000;

qsizetype jsonChars(const QJsonArray& array) {
    return array.isEmpty() ? 0 : QJsonDocument(array).toJson(QJsonDocument::Compact).size();
}

bool startsTurn(const QJsonArray& messages, qsizetype i) {
    return i >= messages.size() || messages.at(i)[QLatin1String("role")].toString() == QLatin1String("user");
}
}

// Se compacta con ficha; si no, se recorta sin más (lo formatea el motor, o el
// contexto es muy pequeño).
bool ChatSession::makesCards() const {
    return m_engine.usesTemplate() && contextLength() >= kCardContext;
}

int ChatSession::cardTokens() const {
    return qMin(kCardTokens, contextLength() / 8);
}

// El mensaje de sistema de ahora: personalidad, memoria, instrucciones de las
// herramientas y, detrás, la ficha de lo que ya no se le manda.
QString ChatSession::systemText() const {
    const QString system = systemPreamble(
        m_personalityBlock, m_memoryBlock, turnTools() ? toolInstructions(m_toolBox.instructions()) : QString(),
        m_memoryNote);
    if (m_card.isEmpty())
        return system;
    return (system.isEmpty() ? QString() : system + QStringLiteral("\n\n")) + cardNote(m_card);
}

// Cuántos caracteres van en un token, según lo que ocupa lo que el motor ya tiene.
double ChatSession::charsPerToken() const {
    if (m_contextUsed <= 256)
        return m_charsPerToken > 0 ? m_charsPerToken : 3.0;
    qsizetype chars = m_lastSystem.size() + jsonChars(m_sentTools) + messageChars(m_turn.user) + m_turn.context.size() +
                      m_turn.answerPrefix.size();
    for (const QJsonArray& messages : {m_history, m_turn.toolMessages})
        for (const QJsonValue& message : messages)
            chars += messageChars(message);
    return qBound(0.5, double(chars) / m_contextUsed, 8.0);
}

// Al acabar una respuesta: si el contexto va lleno, se pide la ficha ya, con todo
// aún en el KV y sin que nadie espere por ella.
void ChatSession::considerCard() {
    if (!makesCards() || m_aside || m_cardTurn->running() || m_engine.asleep() || m_engine.unloading() || imageBusy() ||
        m_runtime.state() != RuntimeClient::State::Ready)
        return;
    // Siempre antes de que el mensaje siguiente tuviera que esperar por ella (`send`).
    const int most = qMin(int(kCardAt * contextLength()),
                          contextLength() - qMax(cardTokens() + kCardMargin, headroom()) - 2 * kCardMargin);
    if (m_contextUsed < most)
        return;
    // El último turno se queda entero: lo más seguro es que se siga hablando de él.
    int last = int(m_history.size()) - 1;
    while (last > 0 && !startsTurn(m_history, last))
        --last;
    // Si lo que llena es ese turno o las instrucciones, compactar no daría sitio.
    qsizetype held = 0;
    for (int i = 0; i < last; ++i)
        held += messageChars(m_history.at(i));
    if (held / charsPerToken() < 2 * cardTokens())
        return;
    m_cardMost = last;
    m_cardTries = 0;
    startCard();
}

// Le pide la ficha al modelo. Con todo en el KV el motor solo lee la petición. Si
// con todo no cabe, resume los turnos más antiguos que quepan, y se sueltan solo
// esos. false si no se pudo pedir.
bool ChatSession::startCard() {
    // La que se empezó al acabar la respuesta sirve también a este mensaje.
    if (m_cardTurn->running())
        return true;
    if (m_history.isEmpty())
        return false;
    // Igual que lo último que leyó el motor: si algo cambiara (las herramientas, el
    // nivel de razonamiento), tendría que leerlo todo otra vez.
    const bool warm = m_contextUsed > 0;
    const QString request = cardRequest(writesSpanish(m_history), !m_card.isEmpty(), m_cardTries > 0);
    TurnPromptParts parts;
    parts.system = warm ? m_lastSystem : systemText();
    parts.tools = warm ? m_sentTools : m_toolBox.declarations();
    parts.thinkingLevel = warm ? m_sentLevel : m_turn.level;
    parts.keepsReasoning = m_engine.keepsReasoning();
    parts.user = chatMessage(QStringLiteral("user"), request);
    parts.temperature = 0;
    parts.blockTokens = cardTokens();

    const double ratio = charsPerToken();
    // La segunda vez, con más holgura: puede que la primera no cupiera.
    const double room = (contextLength() - cardTokens() - kCardMargin) * ratio * (m_cardTries > 0 ? 0.8 : 1.0) -
                        double(parts.system.size() + jsonChars(parts.tools) + request.size());
    qsizetype covers = 0;
    double chars = 0;
    for (qsizetype i = 0; i < m_history.size(); ++i) {
        chars += messageChars(m_history.at(i));
        if (chars > room)
            break;
        if (startsTurn(m_history, i + 1))
            covers = i + 1;
    }
    const bool whole = covers > 0;
    if (!whole)
        for (covers = 1; !startsTurn(m_history, covers);)
            ++covers;
    for (qsizetype i = 0; i < covers; ++i)
        parts.history.append(m_history.at(i));
    // Las imágenes, solo si el motor aún las tiene: volver a subirlas para un
    // resumen no compensa.
    const bool pictures = whole && warm && m_cardTries == 0 && imagesIn(parts.history) <= m_engineImages;
    if (!whole)
        parts.history = shortenedTo(parts.history, qMax(qsizetype(1000), qsizetype(room)));
    else if (!pictures)
        parts.history = withoutImages(parts.history);

    TurnPrompt prompt;
    if (!buildTurnPrompt(m_engine.chatTemplate(), m_runtime.model(), parts, &prompt))
        return false;
    if (prompt.startsOpen) {
        // Sin razonar: se le cierra, y todo el sitio es para la ficha.
        prompt.text += QLatin1Char('\n') + m_runtime.model().thinkClose + QStringLiteral("\n\n");
        prompt.generation.remove(QStringLiteral("thinking_open"));
        prompt.generation.insert(QStringLiteral("max_thinking_tokens"), 0);
    } else if (parts.thinkingLevel > 0) {
        prompt.generation.insert(QStringLiteral("max_thinking_tokens"), kCardThinking);
    }
    // En el motor quedan las imágenes de lo que se le vuelve a mandar.
    m_engineImages = pictures ? imagesIn(parts.history) : 0;
    const int wanted = qMin(oldestToDrop(), m_cardMost);
    m_cardDrops = qMin(wanted, int(covers));
    m_cardShort = m_cardDrops < wanted;
    m_cardTurn->run(prompt.text, prompt.generation, false);
    return true;
}

// Este mensaje no cabe sin compactar: espera a la ficha. false si no se pudo pedir;
// entonces sigue como pueda, sin soltar nada.
bool ChatSession::waitForCard() {
    if (m_turn.phase != TurnState::Phase::RunningTools)
        m_turn.phase = TurnState::Phase::Preparing;
    setState(State::Generating);
    showActivity(tr("Summarizing the conversation to make room…"), QStringLiteral("computer"));
    m_cardTries = 0;
    if (!m_cardTurn->running())
        m_cardMost = int(m_history.size());
    if (startCard())
        return true;
    m_turn.needsCard = false;
    m_turn.cardFailed = true;
    return false;
}

// Seguir con un documento necesita sitio, y suele ocuparlo su principio: lo más
// antiguo se va, que para eso se puede volver a leer. true si hay que esperar a la
// ficha: la llamada se hace después (`cardFinished`).
bool ChatSession::readerWaits(const ChatTool* tool) {
    if (tool != m_documentReader || pageRoom() >= kRoomToRead || m_turn.roomAskedAt == m_turn.toolCallsMade)
        return false;
    m_turn.roomAskedAt = m_turn.toolCallsMade;
    return dropOldest() && m_turn.needsCard && waitForCard();
}

void ChatSession::cardFinished(const QString& written) {
    const QString card = defuseMarks(written, modelMarks());
    const bool waiting = m_turn.phase != TurnState::Phase::None && m_turn.needsCard;
    if (card.isEmpty()) {
        // Falló o salió cortada: todo sigue como estaba.
        if (++m_cardTries < kCardTries && startCard())
            return;
        qWarning("compactar: el modelo no ha dado una ficha válida; no se suelta nada");
        if (waiting) {
            m_turn.needsCard = false;
            m_turn.cardFailed = true;
            // Queda acortar lo que devolvieron las herramientas de este mensaje.
            if (m_turn.phase != TurnState::Phase::RunningTools)
                shrinkToolRounds();
        }
    } else {
        applyCard(card);
        m_turn.needsCard = false;
        // No le cabía leer todo lo que hay que soltar: si aún falta sitio, otra vez.
        if (m_cardShort)
            m_turn.roomMade = false;
    }
    if (!waiting) {
        if (backgroundReady())
            emit backgroundAvailable();
    } else if (m_turn.phase == TurnState::Phase::RunningTools) {
        runNextTool();
    } else {
        dispatchTurn();
    }
}

// Con la ficha ya escrita: se sueltan los turnos antiguos, se guarda y se avisa.
void ChatSession::applyCard(const QString& card) {
    ConversationCard kept;
    kept.text = card;
    for (int i = 0; i < m_cardDrops && i < m_history.size(); ++i)
        kept.upTo = qMax(kept.upTo, m_history.at(i)[QLatin1String("id")].toInteger());
    kept.shownAfter = m_history.isEmpty() ? 0 : m_history.last()[QLatin1String("id")].toInteger();
    // Lo que ocupará ahora, a ojo: el motor lo dirá con la respuesta siguiente.
    const double ratio = charsPerToken();
    const int used = m_contextUsed;
    double fewer = double(m_card.size() - card.size());
    for (int i = 0; i < m_cardDrops && i < m_history.size(); ++i)
        fewer += double(messageChars(m_history.at(i)));
    m_card = card;
    removeOldest(m_cardDrops);
    m_charsPerToken = ratio;
    m_contextGuess = used > 0 ? qMax(0, used - int(fewer / ratio)) : promptEstimate(systemText());
    emit statsChanged();
    if (persistent() && m_conversation > 0 && kept.upTo > 0 && !m_store->addCard(m_conversation, kept))
        setSaveError(m_store->takeWriteError());
    ChatEvent compacted;
    compacted.type = ChatEvent::Type::Compacted;
    compacted.beforeTurn = m_turn.phase != TurnState::Phase::None;
    tell(compacted);
    if (compacted.beforeTurn && m_turn.toolRounds.isEmpty() && m_turn.answerPrefix.isEmpty() &&
        m_turn.phase != TurnState::Phase::RunningTools) {
        chooseTools(m_turn.web);   // con ellos se puede haber ido un documento
        addDeskIndex();            // o el mensaje que llevaba el índice de la mesa
    }
    // Lo apuntado en el proyecto, también a mitad de una tarea: el motor va a leerlo
    // todo otra vez igualmente.
    if (compacted.beforeTurn)
        addAgentNotes();
}

}
