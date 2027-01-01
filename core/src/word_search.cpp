#include "word_search.hpp"

#include <QDir>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QtMath>

#include <algorithm>

#include "text_fold.hpp"

namespace hexcore::detail {
namespace {

const int kMaxWords = 12;
const int kPerFile = 6;      // las que se guardan de cada fichero
const int kShownPerFile = 3;
const int kShown = 20;
const int kChars = 200;

int count(quint32 words) { return int(qPopulationCount(words)); }

}

QStringList WordSearch::wordsOf(const QString& needle) {
    static const QSet<QString> filler{"the", "and", "for", "with", "from", "that", "this", "are", "not", "per", "into",
                                      "los", "las", "del", "que", "con", "una", "uno", "por", "para", "como", "mas", "sus"};
    static const QRegularExpression hump(QStringLiteral("(?<=[a-z0-9])(?=[A-Z])"));
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{N}]+"));
    QString apart = needle;
    apart.replace(hump, QStringLiteral(" "));
    QStringList words;
    for (QString word : fold(apart).split(other, Qt::SkipEmptyParts)) {
        if (word.size() < 3 || filler.contains(word))
            continue;
        // Sin el final: «búsquedas» y «búsqueda», «repetir» y «repetida».
        word = word.left(qMax<qsizetype>(4, word.size() - 2));
        if (!words.contains(word) && words.size() < kMaxWords)
            words.append(word);
    }
    return words;
}

WordSearch::WordSearch(const QString& needle) : m_words(wordsOf(needle)), m_seen(m_words.size(), 0) {}

void WordSearch::look(const QString& file, const QString& text) {
    if (m_words.isEmpty())
        return;
    ++m_looked;
    const QString plain = fold(text);
    quint32 here = 0;
    for (qsizetype i = 0; i < m_words.size(); ++i)
        if (plain.contains(m_words.at(i))) {
            here |= 1u << i;
            ++m_seen[i];
        }
    const int least = m_words.size() == 1 ? 1 : 2;
    if (count(here) < least)
        return;
    const QList<QStringView> folded = QStringView(plain).split(QLatin1Char('\n'));
    QList<quint32> held(folded.size(), 0);
    for (qsizetype n = 0; n < folded.size(); ++n)
        for (qsizetype i = 0; i < m_words.size(); ++i)
            if ((here & (1u << i)) && folded.at(n).contains(m_words.at(i)))
                held[n] |= 1u << i;
    QList<Line> best;
    quint32 before = 0;   // lo que ya lleva la línea anterior, si se contó con esta
    for (qsizetype n = 0; n < held.size(); ++n) {
        // Una frase puede seguir en la línea siguiente, si esa no lo lleva ya todo.
        quint32 with = held.at(n);
        const quint32 next = n + 1 < held.size() ? held.at(n + 1) : 0;
        if (with && next && (with | next) != next)
            with |= next;
        const bool told = (before | with) == before;
        before = with != held.at(n) ? with : 0;
        if (count(with) >= least && !told)
            best.append({int(m_files.size()), int(n) + 1, with, {}});
    }
    if (best.isEmpty())
        return;
    std::stable_sort(best.begin(), best.end(), [](const Line& a, const Line& b) { return count(a.words) > count(b.words); });
    best = best.mid(0, kPerFile);
    const QList<QStringView> lines = QStringView(text).split(QLatin1Char('\n'));
    for (Line& line : best)
        if (line.number <= lines.size()) {
            const QStringView whole = lines.at(line.number - 1).trimmed();
            line.text = whole.left(kChars).toString() + (whole.size() > kChars ? QStringLiteral(" …") : QString());
        }
    m_files.append(file);
    m_lines += best;
}

QString WordSearch::report() const {
    const auto weight = [this](const Line& line) {
        double all = 0;
        for (qsizetype i = 0; i < m_words.size(); ++i)
            if (line.words & (1u << i))
                all += qLn(1.0 + double(m_looked) / qMax(1, m_seen.at(i)));
        return all;
    };
    QList<std::pair<double, const Line*>> ranked;
    for (const Line& line : m_lines)
        ranked.append({weight(line), &line});
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    // Por ficheros, en el orden de su mejor línea.
    QList<int> order;
    QHash<int, QList<const Line*>> shown;
    int total = 0;
    for (const auto& [score, line] : std::as_const(ranked)) {
        if (total >= kShown || score < ranked.first().first * 0.5)
            break;
        QList<const Line*>& mine = shown[line->file];
        if (mine.size() >= kShownPerFile)
            continue;
        if (mine.isEmpty())
            order.append(line->file);
        mine.append(line);
        ++total;
    }
    QString out;
    for (const int file : std::as_const(order)) {
        QList<const Line*>& mine = shown[file];
        std::sort(mine.begin(), mine.end(), [](const Line* a, const Line* b) { return a->number < b->number; });
        out += QDir::toNativeSeparators(m_files.at(file)) + QLatin1Char('\n');
        for (const Line* line : std::as_const(mine))
            out += QStringLiteral("  %1: %2\n").arg(line->number).arg(line->text);
    }
    return out;
}

}
