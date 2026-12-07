#include "hexcore/memory/memory_context.hpp"

#include <QStringList>

#include <algorithm>

namespace hexcore::memory {

namespace {

const char* kHeader =
    "What you know about the person from earlier conversations. They told you this themselves. Use it only "
    "when it is relevant to what they ask; do not list it or recite it, and do not mention that you have a "
    "memory unless they ask. It is written about them; when you use it, talk to them (\"your sister\", not "
    "\"their sister\").";
const char* kFooter =
    "If something here seems out of date, ask; do not assume. Never say that you have saved, remembered or "
    "updated something: the person manages this in Settings.";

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
        // Lo que escribió ella en Configuración va entrecomillado y atribuido:
        // suele estar en primera persona («mi perro…»), y suelto el modelo se
        // lo tomaría como dicho de sí mismo.
        QString line;
        if (fact.origin == FactOrigin::Manual) {
            line = QStringLiteral("- They wrote: \"") + fact.sentence.trimmed().simplified() + QLatin1Char('"');
        } else {
            line = QStringLiteral("- ") + fact.sentence.trimmed().simplified();
            if (!line.endsWith(QLatin1Char('.')) && !line.endsWith(QLatin1Char('!')) && !line.endsWith(QLatin1Char('?')))
                line += QLatin1Char('.');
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

int memoryBudgetChars(int contextTokens) {
    const int tokens = std::min(600, std::max(0, contextTokens) * 3 / 100);
    return tokens * 3;
}

QString systemPreamble(const QString& personality, const QString& memory, const QString& tools) {
    if (personality.isEmpty() && memory.isEmpty())
        return tools;
    QStringList parts;
    for (const QString& part : {personality, memory, tools})
        if (!part.isEmpty())
            parts.append(part);
    return parts.join(QStringLiteral("\n\n"));
}

}
