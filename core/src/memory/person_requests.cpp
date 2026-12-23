#include "hexcore/memory/person_requests.hpp"

#include "hexcore/memory/fact_rules.hpp"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace hexcore::memory {

namespace {

using Words = QSet<QString>;

// Las palabras de `list` (separadas por espacios).
Words wordSet(const char* list) {
    const QStringList all = QString::fromLatin1(list).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return Words(all.cbegin(), all.cend());
}

QStringList phrase(const char* text) {
    return QString::fromLatin1(text).split(QLatin1Char(' '));
}

bool phraseAt(const QStringList& words, qsizetype at, const QStringList& wanted) {
    return at + wanted.size() <= words.size() && std::equal(wanted.cbegin(), wanted.cend(), words.cbegin() + at);
}

bool anyOf(const QStringList& words, const Words& wanted) {
    return std::any_of(words.cbegin(), words.cend(), [&](const QString& word) { return wanted.contains(word); });
}

// Una frase del mensaje, y si es una pregunta. `sentences` quita los signos.
struct Sentence {
    QString text;
    bool question = false;
};

QList<Sentence> messageSentences(const QString& message) {
    QList<Sentence> out;
    qsizetype from = 0;
    for (const QString& text : sentences(message)) {
        const qsizetype at = message.indexOf(text, from);
        const qsizetype end = at < 0 ? -1 : at + text.size();
        if (end >= 0)
            from = end;
        out.append({text, end < 0 ? message.contains(QLatin1Char('?'))
                                  : end < message.size() && message.at(end) == QLatin1Char('?')});
    }
    return out;
}

QString joined(const QStringList& tokens) {
    static const QRegularExpression edges(QStringLiteral("^[\\s,:.\\-]+|[\\s,:\\-]+$"));
    return tokens.join(QLatin1Char(' ')).remove(edges);
}

// Entera si cabe; si no, hasta la última palabra que quepa.
QString fitting(const QString& text) {
    if (text.size() <= kMaxSentence)
        return text;
    const QString head = text.left(kMaxSentence - 1);
    const qsizetype space = head.lastIndexOf(QLatin1Char(' '));
    return head.left(space > 0 ? space : head.size()) + QChar(0x2026);
}

// Las maneras de pedir que se recuerde algo.
struct Asks {
    QList<QStringList> before;  // «recuerda que soy celíaco»
    QList<QStringList> after;   // «soy celíaco, apúntalo»: señalan lo dicho antes
    bool personal = false;      // solo cuentan si hablan de la persona
};

// Las más largas primero: «no te olvides» antes que «no olvides».
const Asks& clearAsks() {
    static const Asks kAsks = {
        {phrase("guarda en tu memoria"), phrase("guarda en la memoria"), phrase("guarda en memoria"),
         phrase("quiero que recuerdes"), phrase("necesito que recuerdes"), phrase("quiero que te acuerdes"),
         phrase("no se te olviden"), phrase("no se te olvide"), phrase("nunca olvides"), phrase("no te olvides"),
         phrase("no olvides"), phrase("recuerda"), phrase("acuerdate"), phrase("apunta"), phrase("apuntate"),
         phrase("anota"), phrase("save to your memory"), phrase("save in your memory"), phrase("save to memory"),
         phrase("i want you to remember"), phrase("i need you to remember"), phrase("id like you to remember"),
         phrase("make sure you remember"), phrase("make sure to remember"), phrase("do not forget"),
         phrase("make a note"), phrase("dont forget"), phrase("remember"), phrase("note"), phrase("memorize"),
         phrase("memorise")},
        {phrase("guardalo en tu memoria"), phrase("guardalo en la memoria"), phrase("guardalo en memoria"),
         phrase("que no se te olvide"), phrase("no se te olvide"), phrase("no lo olvides"), phrase("acuerdate"),
         phrase("recuerdalo"), phrase("apuntalo"), phrase("anotalo"), phrase("recuerda esto"), phrase("apunta esto"),
         phrase("anota esto"), phrase("save it to your memory"), phrase("save this to your memory"),
         phrase("save that to your memory"), phrase("save it to memory"), phrase("save this to memory"),
         phrase("save that to memory"), phrase("do not forget it"), phrase("dont forget it"), phrase("remember it"),
         phrase("remember this"), phrase("remember that")},
        false};
    return kAsks;
}

// Se dicen también de la tarea: «ten en cuenta que el texto es para niños»,
// «haz una tabla y guárdala».
const Asks& looseAsks() {
    static const Asks kAsks = {
        {phrase("ten en cuenta"), phrase("tengas en cuenta"), phrase("ten presente"), phrase("keep in mind"),
         phrase("bear in mind")},
        {phrase("tenlo en cuenta"), phrase("tenlo presente"), phrase("guardalo"), phrase("guardatelo"),
         phrase("guarda esto"), phrase("keep that in mind"), phrase("keep this in mind"), phrase("keep it in mind"),
         phrase("bear that in mind"), phrase("bear it in mind"), phrase("save it"), phrase("save this"),
         phrase("save that")},
        true};
    return kAsks;
}

// Si la frase empieza hablando de la persona: «soy celíaco», «a mi hijo…»,
// «ya no vivo en Gijón». «Escribe mi currículum» no.
bool aboutPerson(const QString& text) {
    static const QList<QStringList> kStarts = {
        phrase("mi"), phrase("mis"), phrase("nuestro"), phrase("nuestra"), phrase("soy"), phrase("tengo"),
        phrase("vivo"), phrase("trabajo"), phrase("prefiero"), phrase("odio"), phrase("me llamo"), phrase("me gusta"),
        phrase("me gustan"), phrase("me encanta"), phrase("me encantan"), phrase("no como"), phrase("no bebo"),
        phrase("my"), phrase("our"), phrase("im"), phrase("ive"), phrase("i am"), phrase("i have"), phrase("i live"),
        phrase("i work"), phrase("i like"), phrase("i love"), phrase("i hate"), phrase("i prefer"),
        phrase("i dont like"), phrase("i dont eat"), phrase("i dont drink"), phrase("i do not like"),
        phrase("i do not eat"), phrase("i do not drink"), phrase("i no longer"),
    };
    static const Words kLead = wordSet("a que yo ya no y pero pues oye hola hey that and but so well");
    const QStringList said = words(normalize(text));
    for (qsizetype at = 0; at < said.size(); ++at) {
        if (std::any_of(kStarts.cbegin(), kStarts.cend(),
                        [&](const QStringList& start) { return phraseAt(said, at, start); }))
            return true;
        if (!kLead.contains(said.at(at)))
            return false;
    }
    return false;
}

QString requested(const QString& message, const Asks& asks) {
    static const Words kLinks = wordSet("de que that esto this");
    // «Eso me recuerda a…», «¿do you remember…», «se apunta»: no es una orden.
    static const Words kNotAnOrder = wordSet("me te se le les nos lo la i you we they to will ill no");
    static const Words kPersonal = wordSet("mi mis soy tengo estoy vivo trabajo me no my i im ive we our nuestro nuestra");
    QString before;
    for (const Sentence& sentence : messageSentences(message)) {
        const QStringList raw = sentence.text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        QStringList plain;
        for (const QString& token : raw)
            plain.append(normalize(token));
        for (qsizetype at = 0; !sentence.question && at < plain.size(); ++at) {
            // Con una coma de por medio sí («no, recuerda que…»).
            if (at > 0 && kNotAnOrder.contains(plain.at(at - 1)) && !raw.at(at - 1).endsWith(QLatin1Char(',')))
                continue;
            for (const QStringList& ask : asks.after) {
                if (!phraseAt(plain, at, ask) || at + ask.size() != plain.size())
                    continue;
                // «Soy celíaco y que no se te olvide»: la «y» es de la petición.
                const bool joint = at > 0 && (plain.at(at - 1) == QLatin1String("y") ||
                                              plain.at(at - 1) == QLatin1String("and"));
                const QString here = joined(raw.mid(0, joint ? at - 1 : at));
                const QString said = words(normalize(here)).size() > 1 ? here : before;
                return asks.personal && !aboutPerson(said) ? QString() : fitting(said);
            }
            for (const QStringList& ask : asks.before) {
                if (!phraseAt(plain, at, ask))
                    continue;
                qsizetype start = at + ask.size();
                bool linked = raw.at(start - 1).endsWith(QLatin1Char(':'));
                while (start < plain.size() && kLinks.contains(plain.at(start))) {
                    linked = linked || plain.at(start) != QLatin1String("de");
                    ++start;
                }
                const QString said = joined(raw.mid(start));
                if (asks.personal ? aboutPerson(said)
                                  : start < plain.size() && (linked || kPersonal.contains(plain.at(start))))
                    return fitting(said);
                break;
            }
        }
        before = sentence.question ? QString() : joined(raw);
    }
    return {};
}

}

QString literalRequest(const QString& message) {
    const QString clear = requested(message, clearAsks());
    return clear.isEmpty() ? requested(message, looseAsks()) : clear;
}

bool asksInPassing(const QString& message) {
    return !requested(message, looseAsks()).isEmpty();
}

ForgetRequest forgetRequest(const QString& message) {
    static const QList<QStringList> kForget = {
        phrase("deja de recordar"), phrase("stop remembering"), phrase("no recuerdes"), phrase("olvidate"),
        phrase("olvida"), phrase("olvidar"), phrase("olvides"), phrase("forget"),
    };
    // Borrar es de muchas cosas: solo cuenta si nombra la memoria.
    static const Words kErase = wordSet("borra borrar borres elimina eliminar elimines quita quitar quites delete "
                                        "remove erase");
    // Lo que puede ir delante de la orden. Con otra cosa no lo es: «no olvides»,
    // «mi madre olvida las llaves», «se me olvida».
    static const Words kPolite = wordSet("por favor please oye hey hex vale ok okay bueno pues ahora now y and quiero "
                                         "que puedes podrias can could would you want need i to necesito ya entonces "
                                         "then so tambien also");
    static const Words kWish = wordSet("want need would");
    static const Words kMemory = wordSet("memoria memory recuerdo recuerdos memories");
    static const Words kMine = wordSet("mi mis mio mia yo soy tengo vivo my im mine");
    static const Words kAll = wordSet("todo todos toda todas all everything");
    static const Words kStops = wordSet("y and pero but porque because");
    static const Words kEmpty = wordSet(
        "el la los las lo un una unos unas de del al a en que mi mis tu tus su sus me te se yo es soy eres son estoy "
        "esta este esto eso ese esa con por para sobre acerca o ya no todo todos toda todas dije dicho conte contado "
        "sabes recuerdas recuerdo recuerdos guardado memoria mio mia como cual donde quien hay tengo ha he llama llamo "
        "the an about that this my your i im is are was were of on at to it what you know told said saved memory "
        "memories everything all from where who how have has am in mine called");
    for (const QString& sentence : sentences(message)) {
        for (const QString& clause : sentence.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const QStringList said = words(normalize(clause));
            qsizetype at = 0;
            // La orden puede empezar por una de esas palabras («ya», «no»): se
            // busca en cada sitio antes de saltarla.
            qsizetype length = 0;
            bool erase = false;
            for (; at < said.size(); ++at) {
                for (const QStringList& order : kForget)
                    if (!length && phraseAt(said, at, order))
                        length = order.size();
                if (!length && kErase.contains(said.at(at))) {
                    length = 1;
                    erase = true;
                }
                if (length || !kPolite.contains(said.at(at)))
                    break;
            }
            if (!length)
                continue;
            // «I forget my dog's name» cuenta algo; «I want you to forget…» lo pide.
            const QStringList lead = said.mid(0, at);
            if (lead.contains(QLatin1String("i")) && !anyOf(lead, kWish))
                continue;
            QStringList rest = said.mid(at + length);
            const auto stop = std::find_if(rest.cbegin(), rest.cend(),
                                           [](const QString& word) { return kStops.contains(word); });
            rest = rest.mid(0, stop - rest.cbegin());
            const bool memory = anyOf(rest, kMemory);
            if (erase && !memory)
                continue;
            ForgetRequest out;
            out.asked = true;
            out.all = anyOf(rest, kAll);
            // «olvida que soy…», pero no «olvida que te dije…».
            const bool stated = rest.size() > 1 &&
                                (rest.first() == QLatin1String("que") || rest.first() == QLatin1String("that")) &&
                                rest.at(1) != QLatin1String("te") && rest.at(1) != QLatin1String("you");
            out.sure = memory || stated || length > 1 || anyOf(rest, kMine);
            for (const QString& word : std::as_const(rest))
                if (!kEmpty.contains(word) && !out.words.contains(word))
                    out.words.append(word);
            const bool aboutPerson = (rest.contains(QLatin1String("sabes")) && rest.contains(QLatin1String("mi"))) ||
                                     (rest.contains(QLatin1String("know")) && rest.contains(QLatin1String("me")));
            out.everything = out.words.isEmpty() && (memory || aboutPerson);
            if (!out.words.isEmpty() || out.everything)
                return out;
        }
    }
    return {};
}

ForgetMatch matchForget(const ForgetRequest& request, const QList<Fact>& confirmed) {
    ForgetMatch out;
    if (!request.asked || request.words.isEmpty())
        return out;
    // «perros» y «perro» son lo mismo.
    const auto singular = [](const QString& word) {
        return word.size() > 3 && word.endsWith(QLatin1Char('s')) ? word.chopped(1) : word;
    };
    QList<Fact> full, partial;
    Words fullSentences;
    for (const Fact& fact : confirmed) {
        Words own;
        for (const QString& word : words(normalize(fact.sentence + QLatin1Char(' ') + fact.quote + QLatin1Char(' ') +
                                                   fact.value + QLatin1Char(' ') + fact.subject + QLatin1Char(' ') +
                                                   fact.attribute)))
            own.insert(singular(word));
        const qsizetype hits = std::count_if(request.words.cbegin(), request.words.cend(),
                                             [&](const QString& word) { return own.contains(singular(word)); });
        if (hits == request.words.size()) {
            full.append(fact);
            fullSentences.insert(normalize(fact.sentence));
        } else if (hits * 2 >= request.words.size()) {
            partial.append(fact);
        }
    }
    if (full.isEmpty()) {
        if (request.sure)
            out.close = partial;
    } else if (request.sure && (request.all || fullSentences.size() == 1)) {
        out.erase = full;
    } else {
        out.close = full;
    }
    return out;
}

}
