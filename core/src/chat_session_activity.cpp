// ChatSession: lo que se ve mientras el modelo trabaja y aún no contesta. Tiene
// que ser lo que hace de verdad: el motor leyendo (con cuánto lleva), el modelo
// pensando el paso siguiente, escribiendo una llamada (con su fichero en cuanto
// lo nombra) o la herramienta corriendo.
#include "hexcore/chat_session.hpp"

#include <QJsonArray>
#include <QRegularExpression>

namespace hexcore {

namespace {
// Con menos que leer que esto se acaba antes de poder verlo.
const int kLongRead = 700;
}

void ChatSession::showActivity(const QString& activity, const QString& kind) {
    if (m_turn.phase == TurnState::Phase::None ||
        (activity == m_turn.shownActivity && kind == m_turn.shownActivityKind))
        return;
    m_turn.shownActivity = activity;
    m_turn.shownActivityKind = kind;
    ChatEvent event;
    event.type = ChatEvent::Type::Activity;
    event.text = activity;
    event.kind = kind;
    tell(event);
}

// El motor cuenta por dónde va leyendo lo que aún no tenía: detrás de lo que ya
// se dice que lee o, si no se dice nada, la conversación o lo adjunto.
void ChatSession::showReading(int processed, int total) {
    if (m_turn.phase != TurnState::Phase::Generating || !m_turn.rawBlock.isEmpty() || total < kLongRead)
        return;
    static const QRegularExpression percent(QStringLiteral(" \\d+ %$"));
    QString what = m_turn.shownActivity;
    what.remove(percent);
    QString kind = m_turn.shownActivityKind;
    if (what.isEmpty() || what == tr("Thinking about the next step…")) {
        what = m_turn.user.value(QLatin1String("documents")).toArray().isEmpty() ? tr("Reading the conversation…")
                                                                                 : tr("Reading what you sent…");
        kind = QStringLiteral("document");
    }
    showActivity(QStringLiteral("%1 %2 %").arg(what).arg(qBound(0, int(qint64(processed) * 100 / total), 99)), kind);
}

// La llamada que está escribiendo: de qué herramienta es y sobre qué, en cuanto
// se ve. `answer`: lo generado, sin el razonamiento.
void ChatSession::showWriting(const QString& answer) {
    const qsizetype start = answer.lastIndexOf(m_runtime.model().tools.callOpen);
    const ToolActivity activity = m_toolBox.writing(start > 0 ? answer.mid(start) : answer);
    // Aún no se ve cuál: no se adivina.
    if (activity.text.isEmpty())
        showThinkingAhead();
    else
        showActivity(activity.text, activity.kind);
}

// Tras una vuelta, pensando: ya no lee ni corre nada. Con el mismo icono, que
// cambiarlo movería el aviso de sitio.
void ChatSession::showThinkingAhead() {
    showActivity(tr("Thinking about the next step…"), m_turn.shownActivityKind);
}

// Una vuelta terminada: lo que ahora lee el modelo es lo que dieron sus llamadas.
void ChatSession::showRound(const QJsonArray& round) {
    QList<ToolCall> calls;
    const ChatTool* last = nullptr;
    for (const QJsonValue& entry : round) {
        const QString name = entry[QLatin1String("name")].toString();
        const ChatTool* tool = m_toolBox.find(name);
        if (tool != last)
            calls.clear();
        last = tool;
        if (!entry[QLatin1String("failed")].toBool())
            calls.append({QString(), name, entry[QLatin1String("arguments")].toObject()});
    }
    if (!last || !m_toolBox.isActive(last))
        last = m_documentTool;
    const ToolActivity activity = calls.isEmpty() ? last->afterwards() : last->reading(calls);
    showActivity(activity.text, activity.kind);
}

}
