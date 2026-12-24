#include "hexcore/memory/matching.hpp"

#include "hexcore/memory/note_rules.hpp"
#include "hexcore/memory/recall.hpp"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <utility>

#include "../text_fold.hpp"
#include "word_family.hpp"

namespace hexcore::memory {

namespace {

// De un mensaje largo (texto pegado, un encargo) solo cuentan el principio y el
// final, que es donde se pide: en todo él siempre coincide algo.
const int kLongMessage = 600;

struct Word {
    QString folded;
    QString topic;       // en singular; vacío si no dice de qué va
    bool name = false;   // con mayúscula sin empezar la frase, o con cifras y letras
    bool own = false;    // detrás de «mi»
    bool any = false;    // detrás de «un»: no es el nombre de nadie
};

QSet<QString> wordSet(const char* list) {
    const QStringList all = QString::fromLatin1(list).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return QSet<QString>(all.cbegin(), all.cend());
}

// «holaaa» es «hola»; las letras dobles se quedan.
QString unstretched(const QString& word) {
    QString out;
    for (qsizetype i = 0; i < word.size();) {
        qsizetype end = i;
        while (end < word.size() && word.at(end) == word.at(i))
            ++end;
        out += word.mid(i, end - i >= 3 && word.at(i).isLetter() ? 1 : end - i);
        i = end;
    }
    return out;
}

QList<Word> wordsOf(const QString& text) {
    static const QSet<QString> kMine = wordSet("mi mis nuestro nuestra nuestros nuestras my our");
    static const QSet<QString> kSome = wordSet("un una unos unas cuantos cuantas");
    QList<Word> out;
    QString before, word;
    bool opening = true;  // lo siguiente empieza frase
    for (const QChar c : text + QLatin1Char(' ')) {
        if (c.isLetterOrNumber()) {
            word += c;
            continue;
        }
        if (!word.isEmpty()) {
            Word w;
            w.folded = unstretched(detail::fold(word));
            if (!isCommonWord(w.folded) && !isFillerWord(w.folded))
                w.topic = w.folded.size() >= 4 && w.folded.endsWith(QLatin1Char('s')) ? w.folded.chopped(1) : w.folded;
            const bool digits = std::any_of(word.cbegin(), word.cend(), [](QChar x) { return x.isDigit(); });
            const bool letters = std::any_of(word.cbegin(), word.cend(), [](QChar x) { return x.isLetter(); });
            w.name = word.size() >= 3 && ((!opening && word.front().isUpper()) || (digits && letters));
            w.own = kMine.contains(before);
            w.any = kSome.contains(before);
            before = w.folded;
            out.append(w);
            word.clear();
            opening = false;
        }
        if (QStringLiteral(".!?¿¡:\n").contains(c))
            opening = true;
    }
    return out;
}

// Si habla de sí misma: «hoy he programado…», «mi código», «I'm writing…». Una
// pregunta cualquiera («¿qué raza de perro es la más tranquila?») no lo hace.
bool aboutThemselves(const QList<Word>& said) {
    static const QSet<QString> kSelf = wordSet("mi mis yo estoy estamos ando voy vamos tengo quiero llevo sigo hoy ayer "
                                               "nuestro nuestra hemos i im ive my myself our today yesterday");
    static const QSet<QString> kTaste = wordSet("gusta gustan gustaba encanta encantan");
    for (qsizetype i = 0; i < said.size(); ++i) {
        if (kSelf.contains(said.at(i).folded))
            return true;
        if (said.at(i).folded == QLatin1String("me") && i + 1 < said.size() && kTaste.contains(said.at(i + 1).folded))
            return true;
        // «he programado», no el «he» inglés.
        if (said.at(i).folded == QLatin1String("he") && i + 1 < said.size())
            for (const char* ending : {"do", "to", "cho", "so"})
                if (said.at(i + 1).folded.endsWith(QLatin1String(ending)))
                    return true;
    }
    return false;
}

// Si la respuesta depende de dónde esté: «¿qué tiempo hará?», «una farmacia cerca».
bool asksAboutHere(const QList<Word>& said) {
    static const QSet<QString> kHere = wordSet("cerca cercano cercana clima llover llovera llueve lluvia weather nearby "
                                               "near rain raining");
    static const QSet<QString> kDoes = wordSet("hace hara hizo va");
    for (qsizetype i = 0; i < said.size(); ++i)
        if (kHere.contains(said.at(i).folded) ||
            (said.at(i).folded == QLatin1String("tiempo") && i + 1 < said.size() && kDoes.contains(said.at(i + 1).folded)))
            return true;
    return false;
}

// Cuánto encaja; 0 si no viene al caso. Hablando de sí misma basta con rozarlo.
int matchScore(const QList<Word>& said, bool personal, const Fact& fact) {
    static const QSet<QString> kProject = wordSet("proyecto project");
    QStringList shared;
    bool own = false, name = false, related = false;
    for (const Word& known : wordsOf(fact.sentence)) {
        if (known.topic.isEmpty())
            continue;
        for (const Word& word : said) {
            if (word.topic.isEmpty())
                continue;
            if (!sameWord(word.topic, known.topic)) {
                // «un gato por la calle» no es el suyo.
                related = related || (personal && !word.any && sameFamily(word.topic, known.topic));
                continue;
            }
            if (!shared.contains(known.topic))
                shared.append(known.topic);
            // Una sola, con la misma forma: «mi trabajo» no es «antes de trabajar».
            own = own || (word.own && word.topic == known.topic);
            name = name || (known.name && word.folded == known.folded && !word.any);
        }
    }
    if (!shared.isEmpty() && (shared.size() >= 2 || own || name || fact.important || fact.priority))
        return 2 * int(shared.size()) + (own ? 2 : 0) + (name ? 2 : 0);
    if (isHome(fact.sentence) && asksAboutHere(said))
        return 1;
    if (!personal)
        return 0;
    // «¿En qué proyecto ando metido?»: lo que tiene entre manos.
    const bool project = isOngoing(fact.sentence) && std::any_of(said.cbegin(), said.cend(), [](const Word& word) {
        return kProject.contains(word.topic);
    });
    return related || project || !shared.isEmpty() ? 1 : 0;
}

}

bool asksWhatIsKnown(const QString& message) {
    // «de mí» y no «de mi perro»: sin tilde, solo si ahí acaba.
    static const QRegularExpression kAsks(
        QStringLiteral("\\b(sabes|recuerdas|acuerdas|conoces|apuntado|guardado)\\b[^.?!\\n]{0,20}\\b(de|sobre) "
                       "(m\u00ed\\b|mi\\s*([.,;:?!]|$))|\\bqui[e\u00e9]n soy( yo)?\\s*([.,;:?!]|$)|"
                       "\\b(know|remember)( [a-z]+)? about me\\b|\\bwho (am i|i am)\\b"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return message.contains(kAsks);
}

QList<Fact> clearMatches(const QString& message, const QList<Fact>& facts, int most) {
    const QString text = message.size() <= kLongMessage
                             ? message : message.left(kLongMessage / 2) + QLatin1Char('\n') + message.right(kLongMessage / 2);
    const QList<Word> said = wordsOf(text);
    const bool personal = aboutThemselves(said);
    QList<std::pair<int, Fact>> scored;
    for (const Fact& fact : facts)
        if (const int score = matchScore(said, personal, fact); score > 0)
            scored.append({score, fact});
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : a.second.confirmedAt > b.second.confirmedAt;
    });
    if (scored.isEmpty() || most <= 0)
        return {};
    // Los prioritarios cogen sitio antes, aunque solo rocen el tema; al que mejor
    // encaja de todos, que es de lo que se habla, no lo dejan fuera.
    const Fact best = scored.first().second;
    const int enough = scored.first().first;
    QList<Fact> first, rest;
    for (const auto& [score, fact] : std::as_const(scored)) {
        if (fact.priority)
            first.append(fact);
        else if (score * 2 >= enough)
            rest.append(fact);
    }
    if (!best.priority && first.size() >= most)
        first = first.mid(0, most - 1);
    return (first + rest).mid(0, most);
}

}
