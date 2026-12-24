#include "hexcore/memory/memory_context.hpp"

#include <QStringList>

#include <algorithm>
#include <utility>

namespace hexcore::memory {

namespace {

// Solo quién es: lo demás no hay que pedirle que se lo calle si no lo tiene.
const char* kHeader =
    "Who the person is, from what they told you themselves in earlier conversations. Use their name, and let this make "
    "your answers right for them (what they cannot eat, how they like things done). "
    "Anything else you know about them comes in a note with their message when it has to do with what they say. These "
    "are their own words, maybe in another language: when you use them, talk to them (\"your sister\") in the language "
    "of this conversation.";
const char* kFooter = "If something here seems out of date, ask; do not assume.";
// Va siempre que la memoria está encendida, haya recuerdos o no, y al final
// (detrás de las herramientas): si no, un modelo con herramientas «recuerda»
// creando un documento. Sin palabras fijas en ningún idioma.
const char* kRememberNote =
    "Memory: this app remembers what the person asks you to remember, by itself. When they say \"remember "
    "that...\" or \"note that...\" about their life, that is not a request for a document: do not call "
    "create_document or any other tool. Just acknowledge it in one short sentence, in the language they are "
    "using, without promising that it is stored. They can see and edit what is kept in Settings. When they ask you "
    "to forget something kept there, the app does it and tells you in a note with their message; without that note "
    "nothing was deleted, so do not say it was: they can do it in Settings, Memory.";

// Cuando lleva la ficha él: cómo, lo dicen las instrucciones de la herramienta.
const char* kNotesNote =
    "Memory: when the person asks you to remember something about their life, call remember; that is not a request "
    "for a document. If a note from the app next to their message says that something was already deleted, do not "
    "call forget for it. They can see and edit everything that is kept in Settings, Memory.";

// Los apartados, en el orden de la ficha.
const std::pair<Section, const char*> kSections[] = {
    {Section::About, "Who they are:"},      {Section::Habits, "Their habits:"},
    {Section::Likes, "What they like:"},    {Section::Dislikes, "What they do not like:"},
    {Section::None, "Other things:"},
};

// Son palabras de la persona (en primera persona, «mi perro…»): van
// entrecomilladas y atribuidas, que sueltas el modelo se las tomaría como
// dichas de sí mismo.
QString factLine(const Fact& fact) {
    const bool literal = fact.origin != FactOrigin::Manual && fact.subject == QLatin1String("nota");
    return (fact.origin == FactOrigin::Manual ? QStringLiteral("- They wrote: \"")
            : literal ? QStringLiteral("- They said on %1: \"")
                            .arg(fact.confirmedAt.toLocalTime().date().toString(Qt::ISODate))
                      : QStringLiteral("- They said: \"")) +
           fact.sentence.trimmed().simplified() + QLatin1Char('"');
}

// Cuántos recuerdos se le enseñan para que la persona diga cuál.
const int kMaxClose = 5;

QString quotedList(const QStringList& sentences) {
    QStringList out;
    for (const QString& sentence : sentences) {
        const QString line = QLatin1Char('"') + sentence.trimmed().simplified() + QLatin1Char('"');
        if (!out.contains(line) && out.size() < kMaxClose)
            out.append(line);
    }
    return out.join(QStringLiteral(", "));
}

}

QString matchingNote(const QList<Fact>& facts) {
    QStringList lines;
    for (const Fact& fact : facts)
        lines.append(factLine(fact));
    if (lines.isEmpty())
        return {};
    return QStringLiteral("(Note from the app, not from the person: what they say has to do with this, which they told "
                          "you in earlier conversations:\n") + lines.join(QLatin1Char('\n')) +
           QStringLiteral("\nThese are their own words. Answer what they say, and link it with this as a friend who "
                          "remembers would: use it to answer better, or ask in a few words how it is going. If it has "
                          "nothing to do after all, leave it out. Do not mention this note.)");
}

MemoryBlock memoryBlock(const QList<Fact>& facts, int maxChars) {
    QList<Fact> confirmed;
    for (const Fact& fact : facts)
        if (fact.state == FactState::Confirmed && !fact.sentence.trimmed().isEmpty())
            confirmed.append(fact);
    // Los prioritarios, los importantes y, dentro de cada grupo, por fecha. `uses` cuenta las veces que un hecho entró en el bloque,
    // no las que sirvió: ordenando por él, con la memoria por encima del tope
    // los que ya estaban sumaban en cada conversación y los nuevos no entraban.
    std::stable_sort(confirmed.begin(), confirmed.end(),
                     [](const Fact& a, const Fact& b) {
                         if (a.priority != b.priority)
                             return a.priority;
                         return a.important != b.important ? a.important : a.confirmedAt > b.confirmedAt;
                     });
    MemoryBlock block;
    const QString header = QString::fromLatin1(kHeader);
    const QString footer = QString::fromLatin1(kFooter);
    // El tope es para los hechos: la cabecera y el pie son fijos (unos 140
    // tokens) y, si contaran, con 4096 de contexto no entraría ninguno.
    qsizetype size = 0;
    QStringList lines;
    QList<Section> places;  // el apartado de cada línea
    for (const Fact& fact : std::as_const(confirmed)) {
        // Dos hechos de la misma frase, una línea.
        const QString line = factLine(fact);
        if (lines.contains(line)) {
            block.used.append(fact.id);
            continue;
        }
        if (size + line.size() + 1 > maxChars)
            continue;  // no cabe entero: fuera, y se prueba con el siguiente
        size += line.size() + 1;
        lines.append(line);
        places.append(fact.section);
        block.used.append(fact.id);
    }
    if (lines.isEmpty())
        return {};
    // Sin ningún apartado, la lista suelta.
    const bool sorted = std::any_of(places.cbegin(), places.cend(), [](Section s) { return s != Section::None; });
    QStringList text{header};
    for (const auto& [section, title] : kSections) {
        if (!places.contains(section))
            continue;
        if (sorted)
            text.append(QString::fromLatin1(title));
        for (qsizetype i = 0; i < lines.size(); ++i)
            if (places.at(i) == section)
                text.append(lines.at(i));
    }
    block.text = text.join(QLatin1Char('\n')) + QLatin1Char('\n') + footer;
    return block;
}

QString rememberNote(bool notes) {
    return QString::fromLatin1(notes ? kNotesNote : kRememberNote);
}

QString forgottenNote(const QStringList& gone) {
    return QStringLiteral("(Note from the app, not from the person: as they asked, this was just deleted from what "
                          "is remembered between conversations: ") + quotedList(gone) +
           QStringLiteral(". Do not use it any more, even if it appears above. Tell them in one short sentence, in "
                          "their language, exactly what was forgotten. No tool is needed for this.)");
}

QString forgetWhichNote(const QStringList& close) {
    return QStringLiteral("(Note from the app, not from the person: nothing was deleted from what is remembered "
                          "between conversations, because it is not clear what they mean. The closest: ") +
           quotedList(close) +
           QStringLiteral(". If they were talking about that, say nothing was forgotten yet and ask which one: they "
                          "can say it again with its exact words (\"forget from your memory that...\", in their "
                          "language) or delete it in Settings, Memory. If they only meant this conversation, ignore "
                          "this note.)");
}

QString forgetAllNote() {
    return QStringLiteral("(Note from the app, not from the person: nothing was deleted. If they want everything "
                          "that is remembered about them forgotten, tell them it is done in Settings, Memory, "
                          "\"Forget everything\".)");
}

int memoryBudgetChars(int contextTokens) {
    const int tokens = std::min(600, std::max(0, contextTokens) * 3 / 100);
    return tokens * 3;
}

}
