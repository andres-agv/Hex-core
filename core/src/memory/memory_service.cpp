#include "hexcore/memory/memory_service.hpp"

#include "hexcore/memory/extraction.hpp"
#include "hexcore/memory/memory_context.hpp"

#include <QDateTime>
#include <QTimer>
#include <QVariantMap>

namespace hexcore::memory {

MemoryService::MemoryService(MemoryStore* store, QObject* parent) : QObject(parent), m_store(store) {}

void MemoryService::setRunner(Runner run, ReadyCheck ready) {
    m_run = std::move(run);
    m_ready = std::move(ready);
}

void MemoryService::setMessageReader(MessageReader read) {
    m_read = std::move(read);
}

void MemoryService::setEnabled(bool enabled) {
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    emit enabledChanged();
    if (m_enabled)
        scheduleRun();
}

bool MemoryService::working() const {
    return !m_turn.isEmpty() || (available() && m_store->nextJob().id != 0);
}

QVariantList MemoryService::factsForView() const {
    QVariantList out;
    if (!available())
        return out;
    for (const Fact& f : m_store->facts(FactState::Confirmed)) {
        out.append(QVariantMap{{QStringLiteral("id"), f.id},
                               {QStringLiteral("sentence"), f.sentence},
                               {QStringLiteral("quote"), f.quote},
                               {QStringLiteral("origin"), originName(f.origin)},
                               {QStringLiteral("conversation"), f.conversationId},
                               {QStringLiteral("confirmedAt"), f.confirmedAt.toLocalTime()}});
    }
    return out;
}

bool MemoryService::add(const QString& text) {
    const QString clean = text.simplified();
    if (!available() || clean.isEmpty() || clean.size() > kMaxSentence)
        return false;
    // Una nota suelta no tiene clave natural: cada una la suya, para que no
    // sustituya a otra.
    const QString key = QStringLiteral("n") + QString::number(QDateTime::currentMSecsSinceEpoch(), 36);
    if (!m_store->addManual(QStringLiteral("nota"), key, clean, clean))
        return false;
    emit factsChanged();
    return true;
}

bool MemoryService::edit(qint64 id, const QString& text) {
    const QString clean = text.simplified();
    if (!available() || clean.isEmpty() || clean.size() > kMaxSentence || !m_store->edit(id, clean, clean))
        return false;
    emit factsChanged();
    return true;
}

bool MemoryService::forget(qint64 id) {
    if (!available() || !m_store->forget(id))
        return false;
    emit factsChanged();
    return true;
}

bool MemoryService::forgetAll() {
    if (!available() || !m_store->forgetAll())
        return false;
    emit factsChanged();
    emit workingChanged();
    return true;
}

QString MemoryService::contextFor(qint64, int contextTokens) {
    if (!m_enabled || !available())
        return {};
    const MemoryBlock block = memoryBlock(m_store->facts(FactState::Confirmed), memoryBudgetChars(contextTokens));
    m_store->markUsed(block.used);
    return block.text;
}

QString MemoryService::closingNote() {
    return m_enabled && available() ? rememberNote() : QString();
}

bool MemoryService::keepsMessage(const QString& personMessage) {
    return m_enabled && available() && asksToRemember(personMessage) && !asksForDocument(personMessage);
}

QSet<qint64> MemoryService::rememberedMessages(qint64 conversation) const {
    QSet<qint64> messages;
    if (!m_enabled || !available() || conversation <= 0)
        return messages;
    for (const Fact& fact : m_store->facts(FactState::Confirmed))
        if (fact.conversationId == conversation && fact.messageId > 0)
            messages.insert(fact.messageId);
    return messages;
}

void MemoryService::turnSaved(qint64 conversation, qint64 userMessage) {
    if (!m_enabled || !available() || !m_read)
        return;
    // Fase 1: solo lo que la persona pide recordar.
    if (!asksToRemember(m_read(conversation, userMessage)))
        return;
    m_store->enqueue(QStringLiteral("extract"), conversation, userMessage);
    emit workingChanged();
    scheduleRun();
}

// Se prueba en la vuelta siguiente del bucle de eventos: quien avisa (la
// sesión) puede estar todavía a medias de lo suyo.
void MemoryService::scheduleRun() {
    if (m_scheduled)
        return;
    m_scheduled = true;
    QTimer::singleShot(0, this, [this] {
        m_scheduled = false;
        tryRun();
    });
}

void MemoryService::tryRun() {
    if (!m_enabled || !available() || !m_turn.isEmpty() || !m_run || !m_ready || !m_read || !m_ready())
        return;
    for (Job job = m_store->nextJob(); job.id != 0; job = m_store->nextJob()) {
        const QString message = m_read(job.conversationId, job.messageId);
        if (message.isEmpty()) {
            // El mensaje ya no existe (se borró la conversación): nada que hacer.
            m_store->finishJob(job.id);
            continue;
        }
        m_store->startJob(job.id);
        const QString turn = m_run(extractionMessages(message), kExtractTokens, kExtractThinking);
        if (turn.isEmpty()) {
            m_store->yieldJob(job.id);
            return;
        }
        m_job = job.id;
        m_turn = turn;
        m_message = message;
        emit workingChanged();
        return;
    }
    emit workingChanged();
}

void MemoryService::backgroundFinished(const QString& id, const QString& answer) {
    if (id.isEmpty() || id != m_turn)
        return;
    const qint64 job = std::exchange(m_job, 0);
    const QString message = std::exchange(m_message, {});
    m_turn.clear();
    const Job info = m_store->job(job);
    const Extraction extraction = parseExtraction(answer);
    if (!extraction.ok) {
        m_store->failJob(job, extraction.error);
    } else {
        QStringList saved;
        // Si pidió recordarlo lo dice el mensaje, no el modelo.
        const bool asked = asksToRemember(message);
        for (Proposal proposal : extraction.proposals) {
            // Fase 1: lo deducido sin que lo pidiera no se guarda (sería un candidato).
            if (!asked)
                continue;
            proposal.explicitRequest = true;
            proposal.sentence = literalSentence(proposal, message);
            if (m_store->propose(proposal, message, info.conversationId, info.messageId) != 0)
                saved.append(proposal.sentence.trimmed());
        }
        m_store->finishJob(job);
        if (!saved.isEmpty()) {
            emit factsChanged();
            for (const QString& sentence : std::as_const(saved))
                emit remembered(sentence);
        }
    }
    emit workingChanged();
    scheduleRun();
}

void MemoryService::backgroundFailed(const QString& id, const QString& reason, bool yielded) {
    if (id.isEmpty() || id != m_turn)
        return;
    const qint64 job = std::exchange(m_job, 0);
    m_turn.clear();
    m_message.clear();
    // Apartado para dejar paso a la persona: vuelve a la cola sin gastar intento
    // y se repite cuando el modelo quede libre (`backgroundAvailable`).
    if (yielded) {
        m_store->yieldJob(job);
    } else {
        m_store->failJob(job, reason);
        scheduleRun();
    }
    emit workingChanged();
}

void MemoryService::backgroundAvailable() {
    scheduleRun();
}

void MemoryService::conversationRemoved(qint64 conversation) {
    if (!available())
        return;
    m_store->conversationRemoved(conversation);
    emit factsChanged();
}

}
