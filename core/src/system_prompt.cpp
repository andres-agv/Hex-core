#include "hexcore/system_prompt.hpp"

#include <QStringList>

namespace hexcore {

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
