#include "hexcore/personality.hpp"

#include <QStringList>

namespace hexcore {

QString personalityBlock(const Personality& p) {
    QStringList lines;
    const QString name = p.name.simplified().left(kMaxPersonalityName);
    const QString userName = p.userName.simplified().left(kMaxPersonalityName);
    const QString instructions = p.instructions.trimmed().left(kMaxInstructions);
    if (!name.isEmpty())
        lines << QStringLiteral("- Your name is %1.").arg(name);
    if (!userName.isEmpty())
        lines << QStringLiteral("- Call the person %1.").arg(userName);
    if (p.tone == QLatin1String("warm"))
        lines << QStringLiteral("- Be warm and close, like a friend who knows the subject.");
    else if (p.tone == QLatin1String("formal"))
        lines << QStringLiteral("- Be formal and polite.");
    else if (p.tone == QLatin1String("direct"))
        lines << QStringLiteral("- Be direct and brief: the answer first, no filler.");
    if (!instructions.isEmpty())
        lines << QStringLiteral("- The person's own instructions:\n") + instructions;
    if (lines.isEmpty())
        return {};
    return QStringLiteral("How the person wants you to be (they set this in Settings; follow it unless it "
                          "conflicts with the rules below):\n") +
           lines.join(QLatin1Char('\n'));
}

}
