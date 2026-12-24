#include "hexcore/memory/note_rules.hpp"

#include "hexcore/memory/fact_rules.hpp"
#include "hexcore/memory/person_requests.hpp"
#include "hexcore/memory/spelling.hpp"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <initializer_list>

namespace hexcore::memory {

namespace {

QString padded(const QString& text) {
    return QLatin1Char(' ') + normalize(text) + QLatin1Char(' ');
}

bool saysAny(const QString& paddedText, std::initializer_list<const char*> phrases) {
    return std::any_of(phrases.begin(), phrases.end(), [&](const char* phrase) {
        return paddedText.contains(QLatin1Char(' ') + QLatin1String(phrase) + QLatin1Char(' '));
    });
}

// Las palabras que dicen de qué va: ni cortas ni de relleno, y en singular.
QSet<QString> weighty(const QString& text) {
    static const QSet<QString> kFiller = [] {
        const QStringList list = QStringLiteral("que los las una unos unas con por para del sus mis tus the and for "
                                                "with that this muy mas pero como esta este son era fue has have "
                                                "gusta gustan like yes about from").split(QLatin1Char(' '));
        return QSet<QString>(list.cbegin(), list.cend());
    }();
    QSet<QString> out;
    for (const QString& word : words(normalize(text)))
        if (word.size() >= 3 && !kFiller.contains(word))
            out.insert(word.size() > 3 && word.endsWith(QLatin1Char('s')) ? word.chopped(1) : word);
    return out;
}

// El trozo entre comas de `sentence` que lleva `quote`; si ninguno, entera.
QString pieceWith(const QString& sentence, const QString& quote) {
    for (const QString& piece : sentence.split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (padded(piece).contains(padded(quote)))
            return piece;
    return sentence;
}

}

QString noteSentence(const QString& quote, const QString& message) {
    const QStringList said = sentences(message);
    for (const QString& part : sentences(quote)) {
        int at = sentenceContaining(said, part);
        QString note = part, theirs = part;
        if (at < 0) {
            // La copió sin las erratas. Si cambió algo más, vale la de la persona.
            const SpelledPiece piece = spelledPiece(said, part);
            if (piece.sentence < 0)
                continue;
            at = piece.sentence;
            theirs = piece.theirs;
            if (!piece.onlyTypos)
                note = theirs;
        }
        // «me gusta el cilantro», copiado de «no me gusta el cilantro».
        if (words(normalize(part)).size() < 2 ||
            negates(normalize(pieceWith(said.at(at), theirs))) != negates(normalize(part)))
            note = said.at(at);
        if (const QString asked = literalRequest(note); !asked.isEmpty())
            note = asked;
        note = note.simplified();
        return note.size() <= kMaxSentence ? note : QString();
    }
    return {};
}

Section guessSection(const QString& sentence) {
    const QString text = padded(sentence);
    if (saysAny(text, {"odio", "detesto", "no soporto", "i hate", "i cant stand", "i dislike"}))
        return Section::Dislikes;
    if (saysAny(text, {"me gusta", "me gustan", "me encanta", "me encantan", "me apasiona", "prefiero", "favorito",
                       "favorita", "favoritos", "favoritas", "i like", "i love", "i enjoy", "i prefer", "i dont like",
                       "i do not like", "favourite", "favorite"}))
        return negates(normalize(sentence)) ? Section::Dislikes : Section::Likes;
    if (saysAny(text, {"suelo", "siempre", "normalmente", "todos los dias", "cada dia", "cada semana", "cada noche",
                       "entre semana", "por las mananas", "por las tardes", "por las noches", "i usually", "i always",
                       "i normally", "every day", "every week", "every morning", "every night"}))
        return Section::Habits;
    if (saysAny(text, {"soy", "me llamo", "tengo", "vivo", "trabajo", "estudio", "mi", "mis", "i am", "im", "my",
                       "i live", "i work", "i study", "i have", "ive"}))
        return Section::About;
    return Section::None;
}

Section settledSection(Section given, const QString& sentence) {
    const Section guess = guessSection(sentence);
    const auto taste = [](Section s) { return s == Section::Likes || s == Section::Dislikes; };
    return given == Section::None || (taste(given) && taste(guess)) ? guess : given;
}

bool isOngoing(const QString& sentence) {
    static const QSet<QString> kBefore = {QStringLiteral("estoy"), QStringLiteral("estamos"), QStringLiteral("ando"),
                                          QStringLiteral("llevo"), QStringLiteral("sigo"), QStringLiteral("im"),
                                          QStringLiteral("am"), QStringLiteral("been")};
    const QStringList said = words(normalize(sentence));
    for (qsizetype i = 0; i < said.size(); ++i) {
        const QString& word = said.at(i);
        if (word.startsWith(QLatin1String("proyecto")) || word == QLatin1String("project") ||
            word == QLatin1String("projects"))
            return true;
        if (!word.endsWith(QLatin1String("ndo")) && !word.endsWith(QLatin1String("ing")))
            continue;
        // «llevo dos años montando», «estoy ahora escribiendo».
        for (qsizetype before = std::max<qsizetype>(0, i - 3); before < i; ++before)
            if (kBefore.contains(said.at(before)))
                return true;
    }
    return false;
}

bool isHome(const QString& sentence) {
    return saysAny(padded(sentence), {"vivo en", "vivimos en", "i live in", "we live in"});
}

bool alwaysKnown(const Fact& fact) {
    const QString text = padded(fact.sentence);
    static const QRegularExpression kSomeoneElse(QStringLiteral(
        " (mi|mis|nuestro|nuestra|nuestros|nuestras|my|our) ([a-z]+ )?(madre|padre|padres|mama|papa|herman[oa]s?|hij[oa]s?|"
        "mujer|marido|espos[oa]|pareja|novi[oa]|abuel[oa]s?|ti[oa]s?|prim[oa]s?|sobrin[oa]s?|suegr[oa]s?|cunad[oa]s?|"
        "niet[oa]s?|amig[oa]s?|jef[ea]|vecin[oa]s?|companer[oa]s?|perr[oa]s?|gat[oa]s?|mother|father|mom|dad|parents|"
        "sister|brother|son|daughter|kids?|wife|husband|partner|girlfriend|boyfriend|friend|boss|dog|cat) "));
    const bool own = !text.contains(kSomeoneElse);
    // Lo primero, la salud, esté dicha como esté: ante la duda, que lo sepa.
    static const QRegularExpression kHealth(QStringLiteral(
        " (alerg|allerg|intoleran|diabet|celiac|coeliac|asma |asthma|embaraz|pregnan|vegetarian|vegan|medic[oa] |doctor "
        "|medicacion|medicament|medication|prohib|anticoag|insulin|epilep|hipertens|marcapas|corazon|penicil|ibuprof|"
        "enfermedad|enferm[oa] |disease|no puedo comer|no puedo tomar|i cant eat|i cant take)"));
    if (own && text.contains(kHealth))
        return true;
    if (!own || isOngoing(fact.sentence) || isHome(fact.sentence))
        return false;
    static const QRegularExpression kAge(QStringLiteral(" tengo \\d+ anos | im \\d+ | i am \\d+ "));
    if (text.contains(kAge) ||
        saysAny(text, {"me llamo", "mi nombre", "llamame", "my name is", "call me",
                       // Cómo hay que hablarle.
                       "respuesta", "respuestas", "contestame", "respondeme", "hablame", "tratame", "tuteame",
                       "explicame", "answers", "replies", "answer me", "talk to me"}))
        return true;
    // «soy electricista», no «soy del Betis», «soy malísimo cocinando» ni un gusto.
    static const QRegularExpression kIs(QStringLiteral(
        " (soy|i am|im) (?!(de|del|fan|hincha|seguidor|seguidora|aficionado|aficionada|muy|mas|un poco|bastante|tan|"
        "bueno|buena|buen|malo|mala|mal|from|very|good|bad|into|a fan|a big)\\b|\\w+isim[oa]\\b)"));
    const bool taste = fact.section == Section::Likes || fact.section == Section::Dislikes;
    if (!taste && text.contains(kIs))
        return true;
    // Un dato importante dicho de otra manera («Voy en silla de ruedas»), si habla de sí
    // misma y no de su trabajo ni de algo suyo («Héctor es un motor»: cuando salga).
    static const QRegularExpression kOfSelf(QStringLiteral(
        "^ (yo )?(no )?(me|voy|estoy|uso|necesito|puedo|oigo|veo|tengo|he|padezco|sufro|prefiero|i|im|ive) "));
    return fact.important && !taste && text.contains(kOfSelf) &&
           !saysAny(text, {"mi", "mis", "my", "soy", "im", "i am", "trabajo", "work", "se llama", "is called",
                           "he creado", "he hecho", "he montado", "he desarrollado", "he programado", "he escrito",
                           "ive made", "ive built", "ive written"});
}

bool sameNote(const QString& one, const QString& other) {
    if (normalize(one) == normalize(other))
        return true;
    const auto all = [](const QString& text) {
        QSet<QString> out;
        for (const QString& word : words(normalize(text)))
            if (word.size() >= 3)
                out.insert(word);
        return out;
    };
    const QSet<QString> mine = all(one);
    return !mine.isEmpty() && mine == all(other) && negates(normalize(one)) == negates(normalize(other));
}

QList<Fact> namedFacts(const QString& text, const QList<Fact>& confirmed) {
    QList<Fact> exact, close;
    const QSet<QString> wanted = weighty(text);
    for (const Fact& fact : confirmed) {
        if (sameNote(fact.sentence, text))
            exact.append(fact);
        else if (!wanted.isEmpty() && weighty(fact.sentence).contains(wanted))
            close.append(fact);
    }
    return exact.isEmpty() ? close : exact;
}

bool mentions(const QString& message, const Fact& fact) {
    return weighty(message).intersects(weighty(fact.sentence));
}

bool letsGo(const QString& message, const Fact& fact) {
    if (!mentions(message, fact))
        return false;
    return forgetRequest(message).asked ||
           saysAny(padded(message),
                   {"olvida", "olvidalo", "olvidate", "olvides", "olvidar", "borra", "borralo", "borrar", "borres",
                    "elimina", "eliminalo", "quita", "quitalo", "ya no", "no hace falta", "deja de", "forget",
                    "delete", "remove", "erase", "no longer", "anymore", "any more", "dont need"});
}

QString sectionName(Section section) {
    switch (section) {
    case Section::None: return {};
    case Section::About: return QStringLiteral("about");
    case Section::Habits: return QStringLiteral("habits");
    case Section::Likes: return QStringLiteral("likes");
    case Section::Dislikes: return QStringLiteral("dislikes");
    }
    return {};
}

Section sectionFromName(const QString& name) {
    const QString key = normalize(name);
    if (key.startsWith(QLatin1String("dislike")) || key.startsWith(QLatin1String("hate")))
        return Section::Dislikes;
    if (key.startsWith(QLatin1String("like")) || key.startsWith(QLatin1String("preference")))
        return Section::Likes;
    if (key.startsWith(QLatin1String("habit")) || key.startsWith(QLatin1String("routine")))
        return Section::Habits;
    if (key.startsWith(QLatin1String("about")) || key.startsWith(QLatin1String("who")) ||
        key.startsWith(QLatin1String("identity")) || key.startsWith(QLatin1String("profile")))
        return Section::About;
    return Section::None;
}

}
