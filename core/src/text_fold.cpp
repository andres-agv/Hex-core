#include "text_fold.hpp"

namespace hexcore::detail {

QString fold(const QString& text, QList<qsizetype>* origin) {
    QString out;
    out.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c.unicode() < 0x80) {
            out += c.toLower();
            if (origin)
                origin->append(i);
            continue;
        }
        for (const QChar base : QString(c).normalized(QString::NormalizationForm_D)) {
            if (base.category() == QChar::Mark_NonSpacing)
                continue;
            for (const QChar folded : QString(base).toCaseFolded()) {
                out += folded;
                if (origin)
                    origin->append(i);
            }
        }
    }
    return out;
}

}
