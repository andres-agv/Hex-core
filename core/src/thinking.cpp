#include "hexcore/thinking.hpp"

namespace hexcore {

namespace {
// Cuánto del final de `text` podría ser el principio de `mark`.
qsizetype partialSuffix(QStringView text, const QString& mark) {
    for (qsizetype n = qMin(text.size(), mark.size() - 1); n > 0; --n)
        if (text.endsWith(QStringView(mark).left(n)))
            return n;
    return 0;
}

void addPiece(QString& to, QStringView piece) {
    const QStringView trimmed = piece.trimmed();
    if (trimmed.isEmpty())
        return;
    if (!to.isEmpty())
        to += QStringLiteral("\n\n");
    to += trimmed;
}
}

ThinkingSplit splitThinking(const QString& raw, const QString& openMark, const QString& closeMark,
                            bool startsOpen, bool final) {
    ThinkingSplit out;
    if (closeMark.isEmpty()) {
        out.answer = raw;
        return out;
    }
    QStringView rest(raw);
    bool thinking = startsOpen;
    QString answer;
    while (true) {
        const QString& mark = thinking ? closeMark : openMark;
        const qsizetype at = mark.isEmpty() ? -1 : rest.indexOf(mark);
        if (at < 0) {
            // Lo que queda es todo de lo mismo, salvo quizá media marca al final.
            const qsizetype held = final || mark.isEmpty() ? 0 : partialSuffix(rest, mark);
            const QStringView piece = rest.left(rest.size() - held);
            if (thinking)
                addPiece(out.thinking, piece);
            else
                answer += piece;
            break;
        }
        if (thinking)
            addPiece(out.thinking, rest.left(at));
        else
            answer += rest.left(at);
        rest = rest.mid(at + mark.size());
        thinking = !thinking;
    }
    out.open = thinking;
    // Tras el pensamiento el modelo suele dejar líneas en blanco.
    qsizetype start = 0;
    while (start < answer.size() && answer.at(start).isSpace())
        ++start;
    out.answer = out.thinking.isEmpty() && !startsOpen ? answer : answer.mid(start);
    return out;
}

bool promptOpensThinking(const QString& prompt, const QString& openMark, const QString& closeMark) {
    const qsizetype openAt = openMark.isEmpty() ? -1 : prompt.lastIndexOf(openMark);
    return openAt >= 0 && prompt.size() - openAt - openMark.size() <= 16 &&
           prompt.indexOf(closeMark, openAt) < 0;
}

}
