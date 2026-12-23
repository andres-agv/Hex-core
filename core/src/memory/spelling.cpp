#include "hexcore/memory/spelling.hpp"

#include "hexcore/memory/fact_rules.hpp"

#include <QList>
#include <QSet>

#include <algorithm>

namespace hexcore::memory {

namespace {

struct Word {
    QString text;      // normalizada
    int token = 0;     // de qué trozo entre espacios sale
    bool fixed = false;  // un nombre propio o un número
};

struct Phrase {
    QStringList tokens;
    QList<Word> words;
};

Phrase phraseOf(const QString& text) {
    Phrase out;
    out.tokens = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    // Todo en mayúsculas no dice qué es un nombre.
    const bool shouting = text == text.toUpper();
    for (int i = 0; i < out.tokens.size(); ++i) {
        const QString& token = out.tokens.at(i);
        const auto letter = std::find_if(token.cbegin(), token.cend(), [](QChar c) { return c.isLetter(); });
        const bool name = i > 0 && !shouting && letter != token.cend() && letter->isUpper();
        for (const QString& word : words(normalize(token))) {
            const bool number = std::any_of(word.cbegin(), word.cend(), [](QChar c) { return c.isDigit(); });
            out.words.append({word, i, name || number});
        }
    }
    return out;
}

bool isVowel(QChar c) {
    return QStringLiteral("aeiou").contains(c);
}

// Las letras que se confunden al empezar una palabra. Con otras, son dos
// palabras: «madre» y «padre».
bool soundAlike(QChar a, QChar b) {
    for (const char* group : {"bv", "csz", "ckq", "gj", "iy"})
        if (QLatin1String(group).contains(a) && QLatin1String(group).contains(b))
            return true;
    return false;
}

// Si entre las dos hay una sola errata: una letra de más, de menos, cambiada o
// dos bailadas. Con dos ya se confunden «hipertenso» e «hipotenso».
bool isTypo(const QString& a, const QString& b) {
    const QString& longer = a.size() >= b.size() ? a : b;
    const QString& shorter = a.size() >= b.size() ? b : a;
    if (longer.size() - shorter.size() > 1)
        return false;
    qsizetype start = 0;
    while (start < shorter.size() && longer.at(start) == shorter.at(start))
        ++start;
    if (longer.size() > shorter.size())
        // «hijo» y «hijos» no son lo mismo; «y» y «ya», tampoco.
        return longer.size() > 3 && longer.mid(start + 1) == shorter.mid(start) &&
               !(start == shorter.size() && longer.endsWith(QLatin1Char('s')));
    if (start + 1 < a.size() && a.at(start) == b.at(start + 1) && a.at(start + 1) == b.at(start) &&
        a.mid(start + 2) == b.mid(start + 2))
        return a.size() > 2;
    if (a.size() <= 3 || a.mid(start + 1) != b.mid(start + 1))
        return false;
    static const QSet<QString> kNumbers{QStringLiteral("sesenta"), QStringLiteral("setenta")};
    if (kNumbers.contains(a) && kNumbers.contains(b))
        return false;
    if (start == 0)
        return soundAlike(a.at(0), b.at(0));
    // «hijo» e «hija».
    return !(start == a.size() - 1 && isVowel(a.at(start)) && isVowel(b.at(start)));
}

QString joined(const QList<Word>& words, const QString& by = {}) {
    QStringList out;
    for (const Word& word : words)
        out.append(word.text);
    return out.join(by);
}

// Cuántas palabras cambian por algo que no es una errata; -1 si no casan.
int changes(const QList<Word>& written, const QList<Word>& fixed, const QSet<QString>& told) {
    if (written.isEmpty() || fixed.isEmpty() ||
        negates(joined(written, QStringLiteral(" "))) != negates(joined(fixed, QStringLiteral(" "))))
        return -1;
    // Las mismas letras, separadas de otra forma: «meencanta».
    if (joined(written) == joined(fixed))
        return 0;
    if (written.size() != fixed.size())
        return -1;
    int out = 0;
    for (qsizetype i = 0; i < written.size(); ++i) {
        const Word &a = written.at(i), &b = fixed.at(i);
        if (a.text != b.text && !told.contains(b.text) && (a.fixed || b.fixed || !isTypo(a.text, b.text)))
            ++out;
    }
    return out;
}

}

bool respells(const QString& fixed, const QString& written, const QString& told) {
    const QStringList said = words(normalize(told));
    return changes(phraseOf(written).words, phraseOf(fixed).words, QSet<QString>(said.cbegin(), said.cend())) == 0;
}

SpelledPiece spelledPiece(const QStringList& sentences, const QString& quote) {
    const QList<Word> wanted = phraseOf(quote).words;
    SpelledPiece close;
    for (int s = 0; s < sentences.size(); ++s) {
        const Phrase phrase = phraseOf(sentences.at(s));
        for (qsizetype size = std::max<qsizetype>(1, wanted.size() - 1); size <= wanted.size() + 1; ++size) {
            for (qsizetype at = 0; at + size <= phrase.words.size(); ++at) {
                const QList<Word> piece = phrase.words.mid(at, size);
                const int changed = changes(piece, wanted, {});
                if (changed < 0 || changed > 1)
                    continue;
                const int first = piece.first().token;
                const SpelledPiece found{s, phrase.tokens.mid(first, piece.last().token - first + 1)
                                                .join(QLatin1Char(' ')), changed == 0};
                if (changed == 0)
                    return found;
                // Cambia una palabra entera: se sabe de qué trozo habla.
                if (close.sentence < 0 && wanted.size() >= 3)
                    close = found;
            }
        }
    }
    return close;
}

bool asksToCorrect(const QString& message) {
    const QString text = normalize(message);
    for (const char* piece : {"correg", "corrig", "corrij", "errata", "ortografia", "mal escrit", "escrito mal",
                              "has escrito", "se escribe", "arregla", "correct", "fix", "typo", "misspel", "spelled",
                              "spelling"})
        if (text.contains(QLatin1String(piece)))
            return true;
    return false;
}

}
