#include "hexcore/memory/memory_service.hpp"

#include "hexcore/memory/extraction.hpp"
#include "hexcore/memory/memory_context.hpp"
#include "hexcore/memory/note_rules.hpp"
#include "hexcore/memory/person_requests.hpp"
#include "hexcore/memory/spelling.hpp"

#include <QDateTime>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <iterator>
#include <utility>

namespace hexcore::memory {

namespace {

QList<Fact> inFront(const QList<Fact>& facts) {
    QList<Fact> out;
    std::copy_if(facts.cbegin(), facts.cend(), std::back_inserter(out), alwaysKnown);
    return out;
}

}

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

QList<Fact> MemoryService::ordered() const {
    QList<Fact> facts = m_store->facts(FactState::Confirmed);
    std::stable_sort(facts.begin(), facts.end(), [](const Fact& a, const Fact& b) {
        return a.priority != b.priority ? a.priority : a.important && !b.important;
    });
    return facts;
}

QVariantList MemoryService::factsForView() const {
    QVariantList out;
    if (!available())
        return out;
    const QList<Fact> facts = ordered();
    const QList<qint64> used = inBlock(facts);
    for (const Fact& f : facts) {
        out.append(QVariantMap{{QStringLiteral("id"), f.id},
                               {QStringLiteral("sentence"), f.sentence},
                               {QStringLiteral("quote"), f.quote},
                               {QStringLiteral("origin"), originName(f.origin)},
                               {QStringLiteral("conversation"), f.conversationId},
                               {QStringLiteral("confirmedAt"), f.confirmedAt.toLocalTime()},
                               {QStringLiteral("section"), sectionName(f.section)},
                               {QStringLiteral("priority"), f.priority},
                               {QStringLiteral("always"), alwaysKnown(f)},
                               {QStringLiteral("fits"), used.contains(f.id)}});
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
    if (!available() || !erase(id))
        return false;
    emit factsChanged();
    return true;
}

bool MemoryService::setPriority(qint64 id, bool priority) {
    if (!available() || !m_store->setPriority(id, priority))
        return false;
    emit factsChanged();
    return true;
}

bool MemoryService::revise(qint64 id, const QString& text, const QString& section) {
    const QString clean = text.simplified();
    if (!available() || clean.isEmpty() || clean.size() > kMaxSentence ||
        !m_store->setSection(id, sectionFromName(section)))
        return false;
    // Con otras palabras es uno nuevo, que hereda el apartado; si no, sigue
    // siendo lo que dijo ella.
    const Fact fact = m_store->fact(id);
    if (clean != fact.sentence.simplified() && clean != fact.quote.simplified())
        m_store->edit(id, clean, clean);
    emit factsChanged();
    return true;
}

void MemoryService::setContextTokens(int tokens) {
    if (tokens <= 0 || tokens == m_contextTokens)
        return;
    m_contextTokens = tokens;
    emit factsChanged();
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
    const MemoryBlock block = memoryBlock(inFront(m_store->facts(FactState::Confirmed)), memoryBudgetChars(contextTokens));
    m_store->markUsed(block.used);
    return block.text;
}

QString MemoryService::closingNote(bool notes) {
    return m_enabled && available() ? rememberNote(notes) : QString();
}

QList<qint64> MemoryService::inBlock(const QList<Fact>& facts) const {
    const QList<Fact> front = inFront(facts);
    if (m_contextTokens > 0)
        return memoryBlock(front, memoryBudgetChars(m_contextTokens)).used;
    QList<qint64> all;
    for (const Fact& fact : front)
        all.append(fact.id);
    return all;
}

NoteAnswer MemoryService::takeNote(const Note& note, const PersonMessage& from) {
    using Outcome = NoteAnswer::Outcome;
    if (!takesNotes())
        return {Outcome::Skipped, QStringLiteral("Not kept: the person has turned the memory off.")};
    const QString sentence = noteSentence(note.quote, from.text);
    if (sentence.isEmpty())
        return {Outcome::Failed,
                QStringLiteral("Error: not kept, because those are not words of the person's last message. Copy the "
                               "part that states the fact as they wrote it, in one short sentence. If it is not in "
                               "that message, do not keep it. To fix the spelling of a sentence that is already "
                               "in the profile, call correct.")};
    const QList<Fact> known = m_store->facts(FactState::Confirmed);
    if (std::any_of(known.cbegin(), known.cend(), [&](const Fact& f) { return sameNote(f.sentence, sentence); }))
        return {Outcome::Skipped, QStringLiteral("It was already in the profile: nothing to do.")};
    // Sustituir quita el viejo de la ficha: solo si se sabe cuál y el mensaje habla de él.
    qint64 replaced = 0;
    if (!note.replaces.isEmpty())
        if (const QList<Fact> old = namedFacts(note.replaces, known); old.size() == 1 && mentions(from.text, old.first()))
            replaced = old.first().id;
    const qint64 id = m_store->addNote(sentence, settledSection(note.section, sentence), note.important,
                                       asksToRemember(from.text) ? FactOrigin::Explicit : FactOrigin::Extracted,
                                       replaced, from.conversation, from.message);
    if (!id)
        return {Outcome::Failed, QStringLiteral("Error: it could not be kept. Do not say that it was.")};
    emit factsChanged();
    emit remembered(sentence);
    QString text = QStringLiteral("Kept in the profile: \"%1\".").arg(sentence);
    if (!note.replaces.isEmpty())
        text += replaced ? QStringLiteral(" The old sentence is gone.")
                         : QStringLiteral(" Nothing was replaced, because it is not clear which sentence is old: if "
                                          "two of them contradict each other, ask the person which one is right.");
    if (alwaysKnown(m_store->fact(id)) && !inBlock(m_store->facts(FactState::Confirmed)).contains(id))
        text += QStringLiteral(" But the profile is full for this model, so in new conversations it will only see this "
                               "one when they bring it up: tell the person, and that they can remove sentences in "
                               "Settings, Memory.");
    return {Outcome::Done, text};
}

NoteAnswer MemoryService::fixNote(const QString& fixed, const PersonMessage& from) {
    using Outcome = NoteAnswer::Outcome;
    if (!takesNotes())
        return {Outcome::Skipped, QStringLiteral("Not changed: the person has turned the memory off.")};
    const QString clean = fixed.simplified();
    if (clean.isEmpty() || clean.size() > kMaxSentence)
        return {Outcome::Failed, QStringLiteral("Error: not changed. Give the whole sentence, short and well written.")};
    const QList<Fact> known = m_store->facts(FactState::Confirmed);
    if (std::any_of(known.cbegin(), known.cend(), [&](const Fact& f) { return f.sentence == clean; }))
        return {Outcome::Skipped, QStringLiteral("The profile already says exactly that: nothing to do.")};
    // Las erratas, siempre; cambiar un nombre o un número, si lo dice ella al pedirlo.
    const auto matching = [&](const QString& told) {
        QList<Fact> out;
        std::copy_if(known.cbegin(), known.cend(), std::back_inserter(out),
                     [&](const Fact& f) { return respells(clean, f.sentence, told); });
        return out;
    };
    QList<Fact> found = matching({});
    if (found.isEmpty() && asksToCorrect(from.text))
        found = matching(from.text);
    if (found.isEmpty())
        return {Outcome::Skipped,
                QStringLiteral("Not changed: no sentence of the profile is that one with only its spelling fixed. "
                               "Give the whole sentence as it is, changing only the misspelled words. If the fact "
                               "itself changed, call remember with replaces. The person can also edit it in "
                               "Settings, Memory.")};
    if (found.size() > 1)
        return {Outcome::Skipped, QStringLiteral("Not changed: more than one sentence is that similar. Ask the person "
                                                 "which one, or to edit it in Settings, Memory.")};
    if (!m_store->respell(found.first().id, clean))
        return {Outcome::Failed, QStringLiteral("Error: it could not be changed. Do not say that it was.")};
    emit factsChanged();
    return {Outcome::Done, QStringLiteral("Corrected in the profile: \"%1\" now reads \"%2\".")
                               .arg(found.first().sentence, clean)};
}

NoteAnswer MemoryService::dropNote(const QString& what, const PersonMessage& from) {
    using Outcome = NoteAnswer::Outcome;
    if (!takesNotes())
        return {Outcome::Skipped, QStringLiteral("Not deleted: the person has turned the memory off.")};
    const QList<Fact> found = namedFacts(what, m_store->facts(FactState::Confirmed));
    if (found.isEmpty())
        return {Outcome::Skipped, QStringLiteral("There is nothing like that in the profile now: nothing was deleted "
                                                 "by this call. If a note from the app says it was already deleted, "
                                                 "that is done.")};
    QStringList close;
    for (const Fact& fact : found)
        close.append(fact.sentence);
    // No tiene vuelta atrás: uno solo, y que sea la persona quien lo deja atrás.
    if (found.size() > 1)
        return {Outcome::Skipped, forgetWhichNote(close)};
    if (!letsGo(from.text, found.first()))
        return {Outcome::Skipped,
                QStringLiteral("Not deleted: the person has not said that they want \"%1\" forgotten. If you think "
                               "they do, ask them.").arg(close.first())};
    if (!erase(found.first().id))
        return {Outcome::Failed, QStringLiteral("Error: it could not be deleted. Do not say that it was.")};
    // Pedirlo y confirmárselo también lo dicen.
    m_store->hideMessage(from.message, from.conversation);
    emit factsChanged();
    return {Outcome::Done, QStringLiteral("Deleted from the profile: \"%1\". Do not use it any more.").arg(close.first())};
}

bool MemoryService::keepsMessage(const QString& personMessage) {
    return m_enabled && available() && asksToRemember(personMessage) && !asksForDocument(personMessage);
}

QString MemoryService::noteFor(const QString& personMessage) {
    m_forgot = false;
    if (!m_enabled || !available())
        return {};
    const ForgetRequest request = forgetRequest(personMessage);
    if (request.everything)
        return forgetAllNote();
    const ForgetMatch match = matchForget(request, m_store->facts(FactState::Confirmed));
    QStringList gone, close;
    for (const Fact& fact : match.erase)
        if (erase(fact.id))
            gone.append(fact.sentence);
    for (const Fact& fact : match.close)
        close.append(fact.sentence);
    if (!gone.isEmpty()) {
        m_forgot = true;
        emit factsChanged();
        return forgottenNote(gone);
    }
    return close.isEmpty() ? QString() : forgetWhichNote(close);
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
    if (std::exchange(m_forgot, false) && available())
        m_store->hideMessage(userMessage, conversation);
    if (!m_enabled || !available() || !m_read)
        return;
    // Solo lo que la persona pide recordar, y si el modelo no lo apuntó ya.
    if (!asksToRemember(m_read(conversation, userMessage)) ||
        rememberedMessages(conversation).contains(userMessage))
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

void MemoryService::saveLiteral(const QString& message, const Job& job) {
    // Con un documento de por medio, lo que quería era el documento.
    if (asksForDocument(message))
        return;
    const QString sentence = literalRequest(message);
    if (sentence.isEmpty() || !m_store->addLiteral(sentence, job.conversationId, job.messageId))
        return;
    emit factsChanged();
    emit remembered(sentence);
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
        if (m_store->job(job).state == Job::State::Failed)
            saveLiteral(message, info);
    } else {
        QStringList saved;
        bool known = false;
        // Si pidió recordarlo lo dice el mensaje, no el modelo.
        const bool asked = asksToRemember(message);
        for (Proposal proposal : extraction.proposals) {
            // Fase 1: lo deducido sin que lo pidiera no se guarda (sería un candidato).
            if (!asked)
                continue;
            proposal.explicitRequest = true;
            proposal.sentence = literalSentence(proposal, message);
            Verdict verdict = Verdict::Invalid;
            const qint64 id = m_store->propose(proposal, message, info.conversationId, info.messageId, &verdict);
            known = known || verdict == Verdict::Duplicate;
            if (id != 0)
                saved.append(proposal.sentence.trimmed());
        }
        m_store->finishJob(job);
        if (!saved.isEmpty()) {
            emit factsChanged();
            for (const QString& sentence : std::as_const(saved))
                emit remembered(sentence);
        } else if (!known) {
            saveLiteral(message, info);
        }
    }
    emit workingChanged();
    scheduleRun();
}

void MemoryService::backgroundFailed(const QString& id, const QString& reason, bool yielded) {
    if (id.isEmpty() || id != m_turn)
        return;
    const qint64 job = std::exchange(m_job, 0);
    const QString message = std::exchange(m_message, {});
    m_turn.clear();
    // Apartado para dejar paso a la persona: vuelve a la cola sin gastar intento
    // y se repite cuando el modelo quede libre (`backgroundAvailable`).
    if (yielded) {
        m_store->yieldJob(job);
    } else {
        m_store->failJob(job, reason);
        const Job info = m_store->job(job);
        if (info.state == Job::State::Failed)
            saveLiteral(message, info);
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
