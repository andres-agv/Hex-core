#include "hexcore/memory/memory_context.hpp"

#include <QStringList>

#include <algorithm>

namespace hexcore::memory {

namespace {

const char* kHeader =
    "What you know about the person from earlier conversations. They told you this themselves. Use it only "
    "when it is relevant to what they ask; do not list it or recite it, and do not mention that you have a "
    "memory unless they ask. These are their own words, maybe in another language: when you use them, talk to "
    "them (\"your sister\") in the language of this conversation.";
const char* kFooter = "If something here seems out of date, ask; do not assume.";
// Va siempre que la memoria está encendida, haya recuerdos o no, y al final
// (detrás de las herramientas): si no, un modelo con herramientas «recuerda»
// creando un documento. Sin palabras fijas en ningún idioma.
const char* kRememberNote =
    "Memory: this app remembers what the person asks you to remember, by itself. When they say \"remember "
    "that...\" or \"note that...\" about their life, that is not a request for a document: do not call "
    "create_document or any other tool. Just acknowledge it in one short sentence, in the language they are "
    "using, without promising that it is stored. They can see and edit what is kept in Settings.";

}

MemoryBlock memoryBlock(const QList<Fact>& facts, int maxChars) {
    QList<Fact> confirmed;
    for (const Fact& fact : facts)
        if (fact.state == FactState::Confirmed && !fact.sentence.trimmed().isEmpty())
            confirmed.append(fact);
    std::stable_sort(confirmed.begin(), confirmed.end(), [](const Fact& a, const Fact& b) {
        if (a.uses != b.uses)
            return a.uses > b.uses;
        return a.confirmedAt > b.confirmedAt;
    });
    MemoryBlock block;
    const QString header = QString::fromLatin1(kHeader);
    const QString footer = QString::fromLatin1(kFooter);
    // El tope es para los hechos: la cabecera y el pie son fijos (unos 140
    // tokens) y, si contaran, con 4096 de contexto no entraría ninguno.
    qsizetype size = 0;
    QStringList lines;
    for (const Fact& fact : std::as_const(confirmed)) {
        // Son palabras de la persona (en primera persona, «mi perro…»): van
        // entrecomilladas y atribuidas, que sueltas el modelo se las tomaría
        // como dichas de sí mismo. Dos hechos de la misma frase, una línea.
        const QString line = (fact.origin == FactOrigin::Manual ? QStringLiteral("- They wrote: \"")
                                                               : QStringLiteral("- They said: \"")) +
                             fact.sentence.trimmed().simplified() + QLatin1Char('"');
        if (lines.contains(line)) {
            block.used.append(fact.id);
            continue;
        }
        if (size + line.size() + 1 > maxChars)
            continue;  // no cabe entero: fuera, y se prueba con el siguiente
        size += line.size() + 1;
        lines.append(line);
        block.used.append(fact.id);
    }
    if (lines.isEmpty())
        return {};
    block.text = header + QLatin1Char('\n') + lines.join(QLatin1Char('\n')) + QLatin1Char('\n') + footer;
    return block;
}

QString rememberNote() {
    return QString::fromLatin1(kRememberNote);
}

int memoryBudgetChars(int contextTokens) {
    const int tokens = std::min(600, std::max(0, contextTokens) * 3 / 100);
    return tokens * 3;
}

QString systemPreamble(const QString& personality, const QString& memory, const QString& tools,
                       const QString& closing) {
    if (personality.isEmpty() && memory.isEmpty() && closing.isEmpty())
        return tools;
    QStringList parts;
    for (const QString& part : {personality, memory, tools, closing})
        if (!part.isEmpty())
            parts.append(part);
    return parts.join(QStringLiteral("\n\n"));
}

}
