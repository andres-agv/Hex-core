#include "desk_text.hpp"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

#include "text_fold.hpp"

namespace hexcore::detail {

namespace {

// Una letra del trozo buscado, como patrón: las comillas y las rayas valen por
// cualquiera de su familia.
QString pattern(QChar c) {
    static const QString single = QStringLiteral("'\u2018\u2019");
    static const QString doubled = QStringLiteral("\"\u201C\u201D\u00AB\u00BB");
    static const QString dashes = QStringLiteral("-\u2013\u2014");
    for (const QString* family : {&single, &doubled, &dashes})
        if (family->contains(c))
            return QLatin1Char('[') + QRegularExpression::escape(*family) + QLatin1Char(']');
    return QRegularExpression::escape(QString(c));
}

const QRegularExpression& spaces() {
    static const QRegularExpression re(QStringLiteral("\\s+"));
    return re;
}

QStringList lines(const QString& text) { return text.split(QLatin1Char('\n')); }

// El nivel de un título (1 a 6 en Markdown; 1 en los de texto llano), o 0.
int level(const QString& line) {
    static const QRegularExpression markdown(QStringLiteral("^(#{1,6})\\s+\\S"));
    static const QRegularExpression plain(
        QStringLiteral("^(cap[ií]tulo|chapter|parte|part)\\b"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    const QString trimmed = line.trimmed();
    if (const QRegularExpressionMatch m = markdown.match(trimmed); m.hasMatch())
        return int(m.capturedLength(1));
    return plain.match(trimmed).hasMatch() ? 1 : 0;
}

QSet<QString> wordsOf(const QString& text) {
    QSet<QString> words;
    for (const QString& word : fold(text).split(QRegularExpression(QStringLiteral("\\W+")), Qt::SkipEmptyParts))
        if (word.size() >= 3)
            words.insert(word);
    return words;
}

}

QList<Span> locate(const QString& text, const QString& piece) {
    QList<Span> found;
    if (piece.trimmed().isEmpty())
        return found;
    for (qsizetype at = text.indexOf(piece); at >= 0; at = text.indexOf(piece, at + piece.size()))
        found.append({at, piece.size()});
    if (!found.isEmpty())
        return found;
    QStringList parts;
    for (const QString& word : piece.split(spaces(), Qt::SkipEmptyParts)) {
        QString part;
        for (const QChar c : word)
            part += pattern(c);
        parts.append(part);
    }
    const QRegularExpression loose(parts.join(QStringLiteral("\\s+")),
                                   QRegularExpression::UseUnicodePropertiesOption);
    for (QRegularExpressionMatchIterator it = loose.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        found.append({m.capturedStart(), m.capturedLength()});
    }
    return found;
}

int lineOf(const QString& text, qsizetype at) {
    return int(QStringView(text).left(qBound(qsizetype(0), at, text.size())).count(QLatin1Char('\n'))) + 1;
}

int lineCount(const QString& text) { return int(text.count(QLatin1Char('\n'))) + 1; }

int wordCount(const QString& text) {
    // Una «#» o una raya sueltas no son palabras.
    int words = 0;
    for (const QString& token : text.split(spaces(), Qt::SkipEmptyParts))
        if (std::any_of(token.cbegin(), token.cend(), [](QChar c) { return c.isLetterOrNumber(); }))
            ++words;
    return words;
}

QStringList headings(const QString& text) {
    QStringList found;
    for (const QString& line : lines(text))
        if (level(line) > 0)
            found.append(line.trimmed());
    return found;
}

QString numbered(const QString& text, int from, int to, int maxChars, int* last) {
    const QStringList all = lines(text);
    from = qMax(1, from);
    to = qMin(int(all.size()), to);
    QString out;
    int shown = from - 1;
    for (int n = from; n <= to; ++n) {
        const QString line = QStringLiteral("%1| %2\n").arg(n).arg(all.at(n - 1));
        // Al menos una línea, aunque sea larga.
        if (n > from && out.size() + line.size() > maxChars)
            break;
        out += line;
        shown = n;
    }
    if (last)
        *last = shown;
    return out;
}

bool section(const QString& text, const QString& title, int* from, int* to) {
    const QString wanted = fold(title.trimmed()).remove(QRegularExpression(QStringLiteral("^#+\\s*")));
    if (wanted.isEmpty())
        return false;
    const QStringList all = lines(text);
    for (int i = 0; i < all.size(); ++i) {
        const int own = level(all.at(i));
        if (own == 0 || !fold(all.at(i)).contains(wanted))
            continue;
        int end = int(all.size());
        for (int k = i + 1; k < all.size(); ++k) {
            const int other = level(all.at(k));
            if (other > 0 && other <= own) {
                end = k;
                break;
            }
        }
        *from = i + 1;
        *to = end;
        return true;
    }
    return false;
}

QStringList nearest(const QString& text, const QString& piece, int count) {
    const QSet<QString> wanted = wordsOf(piece);
    if (wanted.isEmpty())
        return {};
    const QStringList all = lines(text);
    QList<QPair<int, int>> scored;   // palabras en común, línea
    for (int i = 0; i < all.size(); ++i) {
        const int shared = int(wordsOf(all.at(i)).intersect(wanted).size());
        if (shared > 0)
            scored.append({shared, i});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    QStringList out;
    for (qsizetype k = 0; k < scored.size() && k < count; ++k) {
        const int i = scored.at(k).second;
        out.append(QStringLiteral("%1| %2").arg(i + 1).arg(all.at(i).left(300)));
    }
    return out;
}

QStringList matching(const QString& text, const QString& wanted, int maxChars) {
    const QString folded = fold(wanted.trimmed());
    QStringList out;
    if (folded.isEmpty())
        return out;
    const QStringList all = lines(text);
    int used = 0;
    for (int i = 0; i < all.size(); ++i) {
        if (!fold(all.at(i)).contains(folded))
            continue;
        const QString line = QStringLiteral("%1| %2").arg(i + 1).arg(all.at(i).left(400));
        if (used + line.size() > maxChars)
            break;
        used += int(line.size()) + 1;
        out.append(line);
    }
    return out;
}

QList<Repeated> repeatedParagraphs(const QString& text) {
    constexpr int kLong = 25;
    constexpr double kSame = 0.75;
    // Un párrafo por línea, como se escribe en una novela; si las líneas son
    // cortas es que están partidas, y el párrafo acaba en la línea en blanco.
    QStringList rows;
    for (const QString& line : lines(text))
        if (!line.trimmed().isEmpty())
            rows.append(line);
    const bool wrapped = !rows.isEmpty() && wordCount(text) / rows.size() < 15;
    const QStringList pieces =
        wrapped ? text.split(QRegularExpression(QStringLiteral("\\n[ \\t]*\\n")), Qt::SkipEmptyParts) : lines(text);

    QList<Repeated> found;
    // De cada tres palabras seguidas, en qué párrafos están.
    QHash<QString, QList<int>> where;
    QList<int> sizes;
    bool code = false;
    for (const QString& piece : pieces) {
        const bool fence = piece.count(QLatin1String("```")) % 2 == 1;
        const bool skip = code || piece.contains(QLatin1String("```"));
        code = code != fence;
        const QStringList said = fold(piece).split(QRegularExpression(QStringLiteral("\\W+")), Qt::SkipEmptyParts);
        if (skip || said.size() < kLong)
            continue;
        QSet<QString> threes;
        for (qsizetype i = 0; i + 2 < said.size(); ++i)
            threes.insert(said.at(i) + QLatin1Char(' ') + said.at(i + 1) + QLatin1Char(' ') + said.at(i + 2));
        QHash<int, int> shared;
        for (const QString& three : std::as_const(threes))
            for (const int other : where.value(three))
                ++shared[other];
        const bool again = std::any_of(shared.keyValueBegin(), shared.keyValueEnd(), [&](const auto& hit) {
            return hit.second >= kSame * qMax(int(threes.size()), sizes.at(hit.first));
        });
        if (again)
            found.append({piece.simplified().left(60), int(said.size())});
        for (const QString& three : std::as_const(threes))
            where[three].append(int(sizes.size()));
        sizes.append(int(threes.size()));
    }
    return found;
}

QList<Repeated> newlyRepeated(const QString& before, const QString& after) {
    constexpr int kPassage = 50;
    QList<Repeated> now = repeatedParagraphs(after);
    // Lo que ya estaba repetido no es de este cambio.
    for (const Repeated& had : repeatedParagraphs(before)) {
        const auto same = std::find_if(now.begin(), now.end(), [&](const Repeated& r) { return r.start == had.start; });
        if (same != now.end())
            now.erase(same);
    }
    int words = 0;
    for (const Repeated& r : std::as_const(now))
        words += r.words;
    return words >= kPassage ? now : QList<Repeated>();
}

}
