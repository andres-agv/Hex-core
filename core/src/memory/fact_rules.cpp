#include "hexcore/memory/fact_rules.hpp"

#include <QHash>
#include <QSet>

namespace hexcore::memory {

namespace {

// `word` sale como palabra entera en `text` (los dos normalizados). Sin esto
// «ana» colaría dentro de «manzana».
bool hasWord(const QString& text, const QString& word) {
    if (word.isEmpty())
        return false;
    for (qsizetype at = text.indexOf(word); at >= 0; at = text.indexOf(word, at + 1)) {
        const bool start = at == 0 || text.at(at - 1) == QLatin1Char(' ');
        const qsizetype end = at + word.size();
        const bool finish = end == text.size() || text.at(end) == QLatin1Char(' ');
        if (start && finish)
            return true;
    }
    return false;
}

// `piece` sale en `text` empezando y acabando en límite de palabra.
bool hasPhrase(const QString& text, const QString& piece) {
    return hasWord(text, piece);
}

// Las palabras que se exigen de un valor o un sujeto: las de tres letras o más.
// Las de una o dos no aportan y pedirlas rechazaría hechos legítimos.
QStringList significant(const QString& normalized) {
    QStringList out;
    for (const QString& word : words(normalized))
        if (word.size() >= 3)
            out.append(word);
    return out;
}

// El trozo de una frase (normalizada) que lleva todas las palabras `needed`:
// se corta por las comas (que la normalización ya quitó, así que se corta
// antes, ver `clauses`) y por «pero», «sino», «aunque», «but», «although».
// Si ningún trozo las tiene todas, la frase entera.
QStringList clauses(const QString& normalizedSentence) {
    static const QStringList kJoints = {QStringLiteral("pero"), QStringLiteral("sino"), QStringLiteral("aunque"),
                                        QStringLiteral("but"), QStringLiteral("although"),
                                        QStringLiteral("though")};
    QStringList out;
    QStringList current;
    for (const QString& word : words(normalizedSentence)) {
        if (kJoints.contains(word)) {
            if (!current.isEmpty())
                out.append(current.join(QLatin1Char(' ')));
            current.clear();
            continue;
        }
        current.append(word);
    }
    if (!current.isEmpty())
        out.append(current.join(QLatin1Char(' ')));
    return out;
}

QString clauseWith(const QString& rawSentence, const QStringList& needed) {
    const QString whole = normalize(rawSentence);
    for (const QString& comma : rawSentence.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        for (const QString& clause : clauses(normalize(comma))) {
            bool all = true;
            for (const QString& word : needed)
                all = all && hasWord(clause, word);
            if (all)
                return clause;
        }
    }
    return whole;
}

// ¿Respalda esta frase este hecho? Todo en la misma frase:
// sujeto, valor y polaridad. Sin el troceo por frases, «Ana es mi hermana. Luis
// vive en Bilbao» respaldaría que Ana vive en Bilbao.
Verdict sentenceSupports(const QString& rawSentence, const Proposal& proposal, const QString& subject) {
    const QString sentence = normalize(rawSentence);
    if (subject != QLatin1String("yo")) {
        // «hermana» o «proyecto_hex»: cada palabra significativa del sujeto.
        const QStringList parts = significant(QString(subject).replace(QLatin1Char('_'), QLatin1Char(' ')));
        for (const QString& part : parts)
            if (!hasWord(sentence, part))
                return Verdict::ForeignSubject;
    }
    const QString value = normalize(proposal.value);
    const QStringList needed = significant(value);
    for (const QString& word : needed)
        if (!hasWord(sentence, word))
            return Verdict::ValueMissing;
    // Un valor sin palabras significativas («42», «sí») se exige entero.
    if (needed.isEmpty() && !hasPhrase(sentence, value))
        return Verdict::ValueMissing;
    // Polaridad: lo que se guardará (la frase en tercera persona) niega si y
    // solo si niega lo que dijo la persona, mirando el trozo de la frase donde
    // está el valor. Por trozos y no la frase entera porque si no «ya no soy
    // fontanero, ahora soy electricista» no dejaría guardar «electricista»
    // (HERA miraba la frase entera y rechazaba justo las correcciones). Sigue
    // siendo burdo y rechaza de más: un rechazo de más es un dato que la
    // persona puede añadir a mano; uno de menos es guardar lo contrario de lo
    // que dijo.
    // En lo que se guardará se mira el mismo trozo: la frase guardada es la
    // de la persona, y si el sujeto no iba en la cita es la frase entera («mi
    // hermana ya no vive en Oviedo, ahora vive en Vigo»), con el «ya no» del
    // otro trozo.
    const QStringList valueWords = needed.isEmpty() ? words(value) : needed;
    const QString piece = clauseWith(rawSentence, valueWords);
    if (negates(clauseWith(proposal.sentence, valueWords)) != negates(piece))
        return Verdict::Polarity;
    return Verdict::Accepted;
}

}

QString normalize(const QString& text) {
    QString out;
    out.reserve(text.size());
    bool space = true;  // para no empezar con espacio ni repetirlo
    for (const QChar c : text.normalized(QString::NormalizationForm_D)) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        if (c.isLetterOrNumber()) {
            for (const QChar folded : QString(c).toCaseFolded())
                out += folded;
            space = false;
        } else if (c == QLatin1Char('\'') || c == QChar(0x2019)) {
            // «don't» → «dont»: el apóstrofo une, no separa.
            continue;
        } else if (!space) {
            out += QLatin1Char(' ');
            space = true;
        }
    }
    if (out.endsWith(QLatin1Char(' ')))
        out.chop(1);
    return out;
}

QStringList words(const QString& normalized) {
    return normalized.split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

QStringList sentences(const QString& text) {
    QStringList out;
    QString current;
    const auto flush = [&] {
        const QString piece = current.trimmed();
        if (!piece.isEmpty())
            out.append(piece);
        current.clear();
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('\n') || c == QLatin1Char(';') || c == QLatin1Char('!') || c == QLatin1Char('?')) {
            flush();
            continue;
        }
        if (c == QLatin1Char('.')) {
            // 3.5 no es fin de frase.
            const bool betweenDigits = i > 0 && i + 1 < text.size() && text.at(i - 1).isDigit() &&
                                       text.at(i + 1).isDigit();
            if (betweenDigits) {
                current += c;
                continue;
            }
            flush();
            continue;
        }
        // Los signos de apertura del español no separan nada.
        if (c == QChar(0x00BF) || c == QChar(0x00A1)) {
            current += QLatin1Char(' ');
            continue;
        }
        current += c;
    }
    flush();
    return out;
}

int sentenceContaining(const QStringList& messageSentences, const QString& quote) {
    const QString wanted = normalize(quote);
    if (wanted.isEmpty())
        return -1;
    for (int i = 0; i < messageSentences.size(); ++i)
        if (hasPhrase(normalize(messageSentences.at(i)), wanted))
            return i;
    return -1;
}

bool negates(const QString& normalized) {
    static const char* const kMarks[] = {
        "no", "nunca", "jamas", "tampoco", "ni", "sin", "nada", "ningun", "ninguna", "ninguno",
        "not", "never", "nor", "without", "dont", "doesnt", "didnt", "isnt", "arent", "wasnt", "werent",
        "cant", "cannot", "wont", "havent", "hasnt", "hadnt", "neither", "nobody", "nothing", "none",
    };
    for (const char* mark : kMarks)
        if (hasWord(normalized, QLatin1String(mark)))
            return true;
    return false;
}

QString normalizeKeyPart(const QString& part) {
    QString key = normalize(part);
    key.replace(QLatin1Char(' '), QLatin1Char('_'));
    if (key.isEmpty() || key.size() > kMaxKeyPart)
        return {};
    for (const QChar c : key)
        if (!(c.isLetterOrNumber() || c == QLatin1Char('_')))
            return {};
    return key;
}

QString subjectKey(const QString& subject) {
    static const QStringList kSelf = {QStringLiteral("yo"), QStringLiteral("me"), QStringLiteral("mi"),
                                      QStringLiteral("i"), QStringLiteral("myself"), QStringLiteral("user"),
                                      QStringLiteral("usuario"), QStringLiteral("usuaria"), QStringLiteral("persona"),
                                      QStringLiteral("person")};
    const QString key = normalizeKeyPart(subject);
    return kSelf.contains(key) ? QStringLiteral("yo") : key;
}

Verdict checkAgainstMessage(const Proposal& proposal, const QString& message) {
    const QString subject = subjectKey(proposal.subject);
    const QString attribute = normalizeKeyPart(proposal.attribute);
    const QString value = proposal.value.trimmed();
    const QString sentence = proposal.sentence.trimmed();
    if (subject.isEmpty() || attribute.isEmpty() || value.isEmpty() || value.size() > kMaxValue ||
        sentence.isEmpty() || sentence.size() > kMaxSentence || normalize(proposal.quote).isEmpty())
        return Verdict::Invalid;
    // La cita, tal cual y dentro de una sola frase de lo que escribió la persona.
    const QStringList parts = sentences(message);
    const int at = sentenceContaining(parts, proposal.quote);
    if (at < 0)
        return Verdict::NotLiteral;
    return sentenceSupports(parts.at(at), proposal, subject);
}

qint64 correctedFact(const Proposal& proposal, const QString& message, const QList<Fact>& current) {
    if (current.size() <= 1)
        return current.isEmpty() ? 0 : current.first().id;
    // Las palabras de cada uno, y cuántos las usan.
    QList<QSet<QString>> own;
    QHash<QString, int> sharedBy;
    for (const Fact& fact : current) {
        const QStringList all = words(normalize(fact.value + QLatin1Char(' ') + fact.sentence));
        own.append(QSet<QString>(all.cbegin(), all.cend()));
        for (const QString& word : std::as_const(own.last()))
            ++sharedBy[word];
    }
    const QStringList said = words(normalize(message));
    const QStringList fresh = words(normalize(proposal.value));
    qint64 best = 0;
    int bestScore = 0;
    bool tied = false;
    for (qsizetype i = 0; i < current.size(); ++i) {
        int score = 0;
        for (const QString& word : std::as_const(own[i]))
            score += sharedBy.value(word) == 1 && said.contains(word) && !fresh.contains(word);
        if (score > bestScore) {
            best = current.at(i).id;
            bestScore = score;
            tied = false;
        } else if (score == bestScore) {
            tied = true;
        }
    }
    return bestScore > 0 && !tied ? best : 0;
}

Verdict judge(const Proposal& proposal, const QString& message, const QList<Fact>& known, qint64* current) {
    if (current)
        *current = 0;
    const Verdict verdict = checkAgainstMessage(proposal, message);
    if (verdict != Verdict::Accepted)
        return verdict;
    const QString subject = subjectKey(proposal.subject);
    const QString attribute = normalizeKeyPart(proposal.attribute);
    const QString value = normalize(proposal.value);
    QList<Fact> vigentes;
    for (const Fact& fact : known) {
        if (fact.state != FactState::Confirmed && fact.state != FactState::Candidate)
            continue;
        if (fact.subject != subject || fact.attribute != attribute)
            continue;
        if (normalize(fact.value) == value)
            return Verdict::Duplicate;
        if (fact.state == FactState::Confirmed)
            vigentes.append(fact);
    }
    if (!proposal.correction)
        return Verdict::Accepted;   // convive con lo que haya
    if (vigentes.isEmpty())
        return Verdict::NoCurrent;
    if (current)
        *current = correctedFact(proposal, message, vigentes);
    return Verdict::Accepted;
}

QString stateName(FactState state) {
    switch (state) {
    case FactState::Candidate: return QStringLiteral("candidate");
    case FactState::Confirmed: return QStringLiteral("confirmed");
    case FactState::Superseded: return QStringLiteral("superseded");
    case FactState::Rejected: return QStringLiteral("rejected");
    }
    return {};
}

FactState stateFromName(const QString& name, bool* ok) {
    if (ok)
        *ok = true;
    if (name == QLatin1String("candidate")) return FactState::Candidate;
    if (name == QLatin1String("confirmed")) return FactState::Confirmed;
    if (name == QLatin1String("superseded")) return FactState::Superseded;
    if (name == QLatin1String("rejected")) return FactState::Rejected;
    if (ok)
        *ok = false;
    return FactState::Rejected;
}

QString originName(FactOrigin origin) {
    switch (origin) {
    case FactOrigin::Explicit: return QStringLiteral("explicit");
    case FactOrigin::Extracted: return QStringLiteral("extracted");
    case FactOrigin::Manual: return QStringLiteral("manual");
    }
    return {};
}

FactOrigin originFromName(const QString& name, bool* ok) {
    if (ok)
        *ok = true;
    if (name == QLatin1String("explicit")) return FactOrigin::Explicit;
    if (name == QLatin1String("extracted")) return FactOrigin::Extracted;
    if (name == QLatin1String("manual")) return FactOrigin::Manual;
    if (ok)
        *ok = false;
    return FactOrigin::Extracted;
}

QString verdictName(Verdict verdict) {
    switch (verdict) {
    case Verdict::Accepted: return QStringLiteral("accepted");
    case Verdict::NotLiteral: return QStringLiteral("not_literal");
    case Verdict::ValueMissing: return QStringLiteral("value_missing");
    case Verdict::ForeignSubject: return QStringLiteral("foreign_subject");
    case Verdict::Polarity: return QStringLiteral("polarity");
    case Verdict::Duplicate: return QStringLiteral("duplicate");
    case Verdict::NoCurrent: return QStringLiteral("no_current");
    case Verdict::Invalid: return QStringLiteral("invalid");
    }
    return {};
}

}
