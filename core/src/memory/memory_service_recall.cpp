// MemoryService: buscar en las conversaciones anteriores (`recall`), los
// recuerdos que van con un mensaje, y que lo olvidado no vuelva por ahí.
#include "hexcore/memory/memory_service.hpp"

#include "hexcore/memory/fact_rules.hpp"
#include "hexcore/memory/matching.hpp"
#include "hexcore/memory/memory_context.hpp"
#include "hexcore/memory/recall.hpp"

#include <algorithm>
#include <utility>

namespace hexcore::memory {

namespace {

const int kMostTalks = 4;
const int kMostDays = 15;
const int kMostNotes = 3;
// Los que van solos con un mensaje.
const int kMostMatching = 3;
// Si no sale nada, los títulos de las últimas: quien dice «el coche» habló de
// «la furgoneta», y eso lo ve el modelo, no un buscador de palabras.
const int kLastTitles = 40;
const int kTitlesChars = 2400;
// Lo que puede ocupar: unos 1000 tokens, que con el 35B se leen en un momento.
const int kMostChars = 3200;
// Con menos no cabe ni un trozo.
const int kLeastChars = 700;
// Buscando por palabras, «el coche» no encuentra «la furgoneta»: otras palabras
// las sabe el modelo. Se le piden después y no de entrada, que rellenaba.
const char* kOtherWords =
    "call recall once more, with other_words filled in: six words that could have been written instead";

}

void MemoryService::setArchive(FindTalks find, ListTalks list, WeighWords weigh, FindMessages saying) {
    m_find = std::move(find);
    m_list = std::move(list);
    m_weigh = std::move(weigh);
    m_saying = std::move(saying);
}

NoteAnswer MemoryService::recall(const RecallRequest& request) {
    using Outcome = NoteAnswer::Outcome;
    if (!takesNotes() || !m_find || !m_list)
        return {Outcome::Failed, QStringLiteral("Error: not searched, because the person has turned the memory off. "
                                                "Tell them; do not guess what was said.")};
    const int room = std::min(kMostChars, request.room);
    if (room < kLeastChars)
        return {Outcome::Failed, QStringLiteral("Error: not searched, because this conversation is almost full. Tell "
                                                "the person to ask it in a new one.")};
    TalkFilter filter;
    filter.except = request.conversation;
    filter.from = dayFrom(request.from);
    filter.to = dayFrom(request.to);
    if (filter.to.isValid())
        filter.to = filter.to.addDays(1);
    const bool dated = filter.from.isValid() || filter.to.isValid();
    const QStringList words = recallWords(request.query + QLatin1Char(' ') + request.others);
    if (words.isEmpty() && !dated)
        return {Outcome::Failed, QStringLiteral("Error: not searched. Give in query the names or things that were talked "
                                                "about, or the dates in from and to.")};
    if (words.isEmpty()) {
        const QString text =
            titlesText(QStringLiteral("Earlier conversations with this person on those days, by their title:"),
                       withoutForgotten(m_list(filter)).mid(0, kMostDays), room);
        return {Outcome::Done, !text.isEmpty() ? text
                                               : QStringLiteral("There are no earlier conversations on those days. Say "
                                                                "so; do not guess.")};
    }
    const QStringList starts = beginnings(words);
    // Lo que sabe de la persona y no le cabe delante.
    QString notes;
    int count = 0;
    const QList<Fact> facts = ordered();
    const QList<qint64> given = inBlock(facts);
    for (const Fact& fact : facts)
        if (count < kMostNotes && !given.contains(fact.id) && wordsIn(fact.sentence, words) * 2 >= words.size()) {
            notes += QStringLiteral("\n- They said: \"%1\"").arg(fact.sentence.simplified());
            ++count;
        }
    if (!notes.isEmpty())
        notes = QStringLiteral("Also in their profile:") + notes;
    const QList<PastTalk> talks = bestTalks(withoutForgotten(m_find(starts, filter)), words, kMostTalks,
                                            m_weigh ? m_weigh(starts) : QList<double>());
    const QString after =
        request.last ? QStringLiteral("If none of these is about what they ask, tell the person that you do not find it; "
                                      "do not guess what was said.")
                     : QStringLiteral("If none of these is about what they ask, do not give up yet: %1.")
                           .arg(QLatin1String(kOtherWords));
    QStringList text;
    if (const QString found = talksText(talks, words, room - int(notes.size() + after.size())); !found.isEmpty())
        text.append(found);
    if (!text.isEmpty())
        text.append(after);
    if (!notes.isEmpty())
        text.append(notes);
    if (text.isEmpty()) {
        const QString missed = QStringLiteral("Nothing was found in earlier conversations%1 with \"%2\".")
                                   .arg(dated ? QStringLiteral(" on those days") : QString(),
                                        request.query.simplified().left(200));
        const QString titles = request.last ? QString() : titlesText(
            missed + QStringLiteral(" These are the titles of the %1. If one is about the same thing under another "
                                    "name, call recall once more with the words of that title. If none is, do not give "
                                    "up yet: %2.")
                         .arg(dated ? QStringLiteral("conversations on those days") : QStringLiteral("latest ones"),
                              QLatin1String(kOtherWords)),
            withoutForgotten(m_list(filter)).mid(0, kLastTitles), std::min(kTitlesChars, room));
        return {Outcome::Done, !titles.isEmpty() ? titles
                                                 : missed + QStringLiteral(" Tell the person that you do not find it; "
                                                                           "do not guess what was said.")};
    }
    return {Outcome::Done, text.join(QStringLiteral("\n\n"))};
}

QString MemoryService::matchingFor(const QString& personMessage, const QString& shown) {
    if (!m_enabled || !available())
        return {};
    const QList<Fact> known = m_store->facts(FactState::Confirmed);
    if (known.isEmpty())
        return {};
    const QString seen = shown.simplified(), said = normalize(personMessage);
    QList<Fact> unseen;
    for (const Fact& fact : known)
        if (const QString sentence = fact.sentence.simplified(); !sentence.isEmpty() && !seen.contains(sentence) &&
            // Si solo lo repite, no; en «¿sabes si me gusta el café?» es la respuesta.
            normalize(sentence) != said)
            unseen.append(fact);
    if (asksWhatIsKnown(personMessage)) {
        // Todo lo que quepa, como si fuera el bloque.
        const int room = m_contextTokens > 0 ? memoryBudgetChars(m_contextTokens) : kMostChars / 2;
        const QList<qint64> fit = memoryBlock(unseen, room).used;
        unseen.removeIf([&](const Fact& fact) { return !fit.contains(fact.id); });
        return matchingNote(unseen);
    }
    return matchingNote(clearMatches(personMessage, unseen, kMostMatching));
}

// Sin lo que se olvidó; y sin el título, que sale del primer mensaje, si fue ese.
QList<PastTalk> MemoryService::withoutForgotten(const QList<PastTalk>& talks) const {
    const QSet<qint64> hidden = m_store->hiddenMessages();
    const QDateTime since = m_store->forgottenUntil();
    QList<PastTalk> out;
    for (PastTalk talk : talks) {
        if (hidden.contains(talk.question) || hidden.contains(talk.answer) || (since.isValid() && talk.when <= since))
            continue;
        if (hidden.contains(talk.opening) || (since.isValid() && talk.opened <= since))
            talk.title.clear();
        // De los días solo se enseña el título.
        if (talk.question != 0 || !talk.title.isEmpty())
            out.append(talk);
    }
    return out;
}

bool MemoryService::erase(qint64 id) {
    // El recuerdo y los que sustituyó: de cada uno, dónde lo dijo y todos los
    // mensajes que lo repiten.
    QList<MessagePlace> said;
    int found = 0;
    for (Fact f = m_store->fact(id); f.id != 0 && found < 50; f = m_store->fact(f.replaces), ++found) {
        if (f.messageId > 0)
            said.append({f.messageId, f.conversationId});
        if (const QStringList words = statementWords(f.sentence); m_saying && !words.isEmpty())
            said += m_saying(words);
    }
    // Primero se esconden: si no se puede, no se da por olvidado.
    return found > 0 && m_store->hideMessages(said) && m_store->forget(id);
}

}
