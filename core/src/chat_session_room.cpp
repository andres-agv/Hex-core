// ChatSession: hacer sitio en el contexto. Cuánto ocupará el prompt, soltar
// los turnos más antiguos y, en una tarea larga de un solo mensaje, acortar lo
// que devolvieron las herramientas.
#include "hexcore/chat_session.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#include "chat_messages.hpp"
#include "chat_tools.hpp"
#include "desk_tool.hpp"
#include "plan_tool.hpp"

namespace hexcore {

using namespace detail;

// Lo que ocupa un mensaje, en caracteres. Una imagen ocupa unos cientos de
// tokens, sea cual sea su texto; lo razonado, solo si se le devuelve.
qsizetype ChatSession::messageChars(const QJsonValue& message) const {
    const QJsonArray calls = message[QLatin1String("tool_calls")].toArray();
    return message[QLatin1String("content")].toString().size() + message[QLatin1String("app")].toString().size() + 16 +
           900 * message[QLatin1String("images")].toArray().size() + documentChars(message) +
           (calls.isEmpty() ? 0 : QJsonDocument(calls).toJson(QJsonDocument::Compact).size()) +
           (m_engine.keepsReasoning() ? message[QLatin1String("reasoning_content")].toString().size() : 0);
}

// Si el último índice de la mesa que hay en la conversación es `index`: el
// modelo ya lo tiene, con el mensaje en el que se envió.
bool ChatSession::deskIndexSent(const QString& index) const {
    if (index.isEmpty())
        return true;
    for (qsizetype i = m_history.size() - 1; i >= 0; --i) {
        const QString app = m_history.at(i).toObject().value(QStringLiteral("app")).toString();
        if (app.startsWith(Desk::overviewStart()))
            return app == index || app.startsWith(index + QStringLiteral("\n\n"));
    }
    return false;
}

// Pone con el mensaje el índice de la mesa, mirando antes los ficheros: pueden
// haber cambiado fuera. Se queda con el mensaje en el que fue: solo se manda otro si
// la mesa cambió o ese mensaje ya no está (se reabrió, se hizo sitio).
void ChatSession::addDeskIndex() {
    if (!m_toolBox.isActive(m_deskTool) || m_turn.context.startsWith(Desk::overviewStart()))
        return;
    m_desk.refresh();
    const QString index = m_desk.overview(qBound(800, contextLength() * 3 / 8, 6000));
    if (!deskIndexSent(index))
        m_turn.context = m_turn.context.isEmpty() ? index : index + QStringLiteral("\n\n") + m_turn.context;
}

// El sitio que conviene tener libre antes de pedir un tramo de respuesta.
int ChatSession::headroom() const {
    return qMin(contextLength() / 2, m_blockTokens + 512);
}

// Suelta los turnos más antiguos. Si primero hay que resumirlos, aquí solo se deja
// pedido: `dispatchTurn` (o la herramienta que lo pidió) espera a la ficha.
// Devuelve false si no queda nada que quitar, o si no se pudieron resumir.
bool ChatSession::dropOldest() {
    if (makesCards()) {
        if (m_history.isEmpty() || m_turn.cardFailed)
            return false;
        m_turn.needsCard = true;
        return true;
    }
    const int count = oldestToDrop();
    if (count == 0)
        return false;
    removeOldest(count);
    return true;
}

// Cuántos mensajes del principio hay que quitar para dejar la conversación en la
// mitad del contexto, la misma regla que helios_server. Siguen en pantalla. El
// tamaño de cada turno se estima por sus caracteres, con la proporción que da
// lo que ya hay en el KV. 0 si no queda nada que quitar.
int ChatSession::oldestToDrop() const {
    const auto chars = [this](const QJsonValue& message) { return messageChars(message); };
    const auto role = [](const QJsonValue& message) {
        return message.toObject().value(QStringLiteral("role")).toString();
    };
    // Un mensaje de sistema al principio no se toca.
    const int sys = !m_history.isEmpty() && role(m_history.first()) == QLatin1String("system") ? 1 : 0;
    const int old = int(m_history.size()) - sys;
    if (old <= 0)
        return 0;
    qsizetype held = 0;
    for (const QJsonValue& message : std::as_const(m_history))
        held += chars(message);
    const double charsPerToken = m_contextUsed > 256 ? double(held) / m_contextUsed
                                 : m_charsPerToken > 0 ? m_charsPerToken : 3.0;
    // La ficha también ocupa.
    const double budget = (0.5 * contextLength() - (makesCards() ? cardTokens() : 0)) * charsPerToken;
    double left = double(held + chars(m_turn.user) + m_turn.answerPrefix.size());
    int count = 0;
    while (count < old && (count == 0 || left > budget))
        left -= chars(m_history.at(sys + count++));
    // Lo que queda empieza por un mensaje de la persona.
    while (count < old && role(m_history.at(sys + count)) != QLatin1String("user"))
        ++count;
    return count;
}

void ChatSession::removeOldest(int count) {
    const int sys = !m_history.isEmpty() && m_history.first()[QLatin1String("role")].toString() == QLatin1String("system") ? 1 : 0;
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
}

// Lo que ocupará el prompt, en tokens, contado por encima (unos 3 caracteres
// por token, si no se sabe cuántos son en esta conversación): el sistema, las herramientas, la
// conversación y el mensaje con lo que lleva.
int ChatSession::promptEstimate(const QString& system) const {
    qsizetype chars = system.size() + m_turn.context.size() + m_turn.appNote.size() + messageChars(m_turn.user) +
                      QJsonDocument(m_toolBox.declarations()).toJson(QJsonDocument::Compact).size();
    for (const QJsonValue& message : m_history)
        chars += messageChars(message);
    return int(chars / (m_charsPerToken > 0 ? m_charsPerToken : 3.0));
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

}
