#include "hexcore/background_turns.hpp"

#include "hexcore/thinking.hpp"

#include <QJsonArray>
#include <QJsonObject>

#include <utility>

namespace hexcore {

BackgroundTurns::BackgroundTurns(RuntimeClient& runtime, QObject* parent) : QObject(parent), m_runtime(runtime) {
    connect(&m_runtime, &RuntimeClient::turnStarted, this, [this](const QString& id) {
        // Se canceló antes de que el motor lo activara: la cancelación se envía ahora.
        if (m_cancelled.removeOne(id))
            m_runtime.cancel(id);
    });
    connect(&m_runtime, &RuntimeClient::turnCompleted, this, [this](const QString& id, const QJsonObject& event) {
        m_cancelled.removeOne(id);
        if (m_id.isEmpty() || id != m_id)
            return;
        m_id.clear();
        if (event.value(QStringLiteral("finish_reason")).toString() == QLatin1String("cancelled")) {
            emit failed(id, QStringLiteral("cancelled"), true);
            return;
        }
        const ModelInfo& model = m_runtime.model();
        const QString visible = event.value(QStringLiteral("visible_text")).toString();
        emit finished(id, splitThinking(visible, model.thinkOpen, model.thinkClose, m_startsOpen, true).answer.trimmed());
    });
    connect(&m_runtime, &RuntimeClient::requestFailed, this,
            [this](const QString& id, const QString& code, const QString& message, const QJsonObject&) {
        m_cancelled.removeOne(id);
        if (id == m_openId) {
            // Sin sitio para la sesión auxiliar en este motor: nada de fondo
            // hasta que se cargue otro. Si ya existía, vale.
            m_openId.clear();
            if (code != QLatin1String("session_exists"))
                m_unavailable = true;
        } else if (!m_id.isEmpty() && id == m_id) {
            m_id.clear();
            emit failed(id, message.isEmpty() ? code : message, code == QLatin1String("cancelled"));
        }
    });
}

void BackgroundTurns::engineStarted() {
    drop(false);
    m_session = false;
    m_unavailable = false;
    m_openId.clear();
    m_cancelled.clear();
}

QString BackgroundTurns::run(const QString& prompt, int maxTokens, int thinkingTokens, bool startsOpen,
                             int sessionLength) {
    if (!idle())
        return {};
    if (!m_session) {
        m_session = true;
        m_openId = m_runtime.send({{QStringLiteral("type"), QStringLiteral("session_open")},
                                   {QStringLiteral("session"), QStringLiteral("aux")},
                                   {QStringLiteral("max_seq_len"), sessionLength}});
    }
    // Sin reset: con reuse_prefix el motor se queda con lo común (las
    // instrucciones del extractor, iguales cada vez) y solo procesa lo nuevo.
    m_startsOpen = startsOpen;
    QJsonObject generation{{QStringLiteral("max_visible_tokens"), qMax(1, maxTokens)},
                           {QStringLiteral("max_thinking_tokens"), qMax(0, thinkingTokens)},
                           {QStringLiteral("temperature"), 0},
                           {QStringLiteral("preformatted"), true},
                           {QStringLiteral("reuse_prefix"), true},
                           {QStringLiteral("close_turn"), false},
                           {QStringLiteral("prefill_progress"), true}};
    if (startsOpen)
        generation.insert(QStringLiteral("thinking_open"), true);
    const QJsonObject message{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), prompt}};
    m_id = m_runtime.sendTurn({message}, generation, QStringLiteral("aux"));
    return m_id;
}

void BackgroundTurns::drop(bool cancelInEngine) {
    if (m_id.isEmpty())
        return;
    const QString id = std::exchange(m_id, {});
    if (cancelInEngine && m_runtime.state() == RuntimeClient::State::Ready) {
        // Si aún no estaba activo, el motor lo rechaza: se repite al activarse.
        m_runtime.cancel(id);
        m_cancelled.append(id);
    }
    emit failed(id, QStringLiteral("yielded"), true);
}

}
