#include "xlsx_formulas.hpp"

#include "xlsx_cells.hpp"

#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <tuple>

namespace hexcore::detail {

// Lo que vale en cualquier idioma: el fichero guarda las fórmulas en inglés y con
// comas, y un modelo que habla español escribe a veces SUMA(A1;B1).
QString inEnglish(QString formula) {
    static const QHash<QString, QString> names{
        {"SUMA", "SUM"}, {"PROMEDIO", "AVERAGE"}, {"SI", "IF"}, {"CONTAR", "COUNT"}, {"CONTARA", "COUNTA"},
        {"SUMAR.SI", "SUMIF"}, {"SUMAR.SI.CONJUNTO", "SUMIFS"}, {"CONTAR.SI", "COUNTIF"},
        {"CONTAR.SI.CONJUNTO", "COUNTIFS"}, {"PROMEDIO.SI", "AVERAGEIF"}, {"BUSCARV", "VLOOKUP"},
        {"BUSCARH", "HLOOKUP"}, {"INDICE", "INDEX"}, {"ÍNDICE", "INDEX"}, {"COINCIDIR", "MATCH"},
        {"REDONDEAR", "ROUND"}, {"ENTERO", "INT"}, {"RESIDUO", "MOD"}, {"SI.ERROR", "IFERROR"}, {"Y", "AND"},
        {"O", "OR"}, {"NO", "NOT"}, {"HOY", "TODAY"}, {"AHORA", "NOW"}, {"AÑO", "YEAR"}, {"MES", "MONTH"},
        {"DIA", "DAY"}, {"DÍA", "DAY"}, {"FECHA", "DATE"}, {"CONCATENAR", "CONCATENATE"}, {"PRODUCTO", "PRODUCT"},
        {"SUMAPRODUCTO", "SUMPRODUCT"}, {"IZQUIERDA", "LEFT"}, {"DERECHA", "RIGHT"}, {"LARGO", "LEN"},
        {"TEXTO", "TEXT"}, {"DESVEST", "STDEV"}, {"MEDIANA", "MEDIAN"}, {"PAGO", "PMT"}};
    // Las de después de 2007 llevan delante una marca; sin ella sale #NAME?.
    static const QSet<QString> recent{"CONCAT", "TEXTJOIN", "IFS", "SWITCH", "MAXIFS", "MINIFS", "XLOOKUP", "XMATCH",
                                      "FILTER", "UNIQUE", "SORT", "SORTBY", "SEQUENCE", "LET", "DAYS", "STDEV.S",
                                      "STDEV.P", "VAR.S", "VAR.P", "RANK.EQ", "RANK.AVG", "PERCENTILE.INC"};
    // Y estas dos, otra más.
    static const QSet<QString> sheetOnly{"FILTER", "SORT"};
    static const QRegularExpression marks(QStringLiteral("^(_XLFN\\.)?(_XLWS\\.)?"));
    static const QRegularExpression call(QStringLiteral("[\\p{L}_][\\p{L}\\p{N}_.]*(?=\\()"));
    // Lo de entre comillas (textos y nombres de hoja) no se toca.
    QString out;
    qsizetype at = 0;
    while (at < formula.size()) {
        const QChar quote = formula.at(at);
        if (quote == QLatin1Char('"') || quote == QLatin1Char('\'')) {
            const qsizetype end = formula.indexOf(quote, at + 1);
            const qsizetype next = end < 0 ? formula.size() : end + 1;
            out += QStringView(formula).mid(at, next - at);
            at = next;
            continue;
        }
        qsizetype next = at;
        while (next < formula.size() && formula.at(next) != QLatin1Char('"') && formula.at(next) != QLatin1Char('\''))
            ++next;
        QString piece = formula.mid(at, next - at);
        piece.replace(QLatin1Char(';'), QLatin1Char(','));
        QString made;
        qsizetype from = 0;
        for (auto it = call.globalMatch(piece); it.hasNext();) {
            const QRegularExpressionMatch match = it.next();
            QString name = match.captured(0).toUpper();
            // El modelo puede traer la marca puesta: va en minúsculas y una sola vez.
            const qsizetype marked = marks.match(name).capturedLength();
            name.remove(0, marked);
            name = names.value(name, name);
            made += QStringView(piece).mid(from, match.capturedStart() - from);
            made += (marked > 0 || recent.contains(name) ? QStringLiteral("_xlfn.") : QString()) +
                    (sheetOnly.contains(name) ? QStringLiteral("_xlws.") : QString()) + name;
            from = match.capturedEnd();
        }
        out += made + piece.mid(from);
        at = next;
    }
    return out;
}

// Si Excel la va a entender: comillas y paréntesis cerrados, nada a medias y solo
// hojas que están. Fuera también lo que saldría del libro (otros ficheros, la
// red o un programa): quien lo abre no lo espera.
bool soundFormula(const QString& formula, const QStringList& sheets) {
    static const QRegularExpression outside(QStringLiteral("\\b(WEBSERVICE|HYPERLINK|CALL|REGISTER(\\.ID)?|RTD|DDE)\\s*\\("),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression sheet(QStringLiteral("(?:'((?:[^']|'')+)'|([\\p{L}\\p{N}_.]+))!"));
    static const QRegularExpression empty(QStringLiteral("^\\s*$|[-+*/^&=<>,(]\\s*$|^\\s*[*/^&=<>,)]|[*/^&]\\s*[*/^&)]"));
    QString bare;
    int depth = 0;
    bool text = false;
    for (const QChar c : formula) {
        if (c == QLatin1Char('"')) {
            text = !text;
            bare += QLatin1Char('0');
            continue;
        }
        if (text)
            continue;
        bare += c;
        if (c == QLatin1Char('('))
            ++depth;
        else if (c == QLatin1Char(')') && --depth < 0)
            return false;
    }
    if (text || depth != 0 || formula.size() > 8000 || outside.match(bare).hasMatch() || empty.match(bare).hasMatch())
        return false;
    for (auto it = sheet.globalMatch(bare); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const QString name = match.captured(1).replace(QLatin1String("''"), QLatin1String("'")) + match.captured(2);
        if (!sheets.contains(name, Qt::CaseInsensitive))
            return false;
    }
    static const QRegularExpression odd(QStringLiteral("[\\[\\]{}|\\\\`~@#?¿¡]"));
    return !odd.match(QString(bare).remove(sheet)).hasMatch() && bare.count(QLatin1Char('\'')) % 2 == 0;
}

bool meantAsFormula(const QString& formula) {
    static const QRegularExpression text(QStringLiteral("\"[^\"]*\""));
    static const QRegularExpression sign(QStringLiteral("^\\s*[=<>~!]"));
    static const QRegularExpression uses(
        QStringLiteral("[\\p{L}_][\\p{L}\\p{N}_.]*\\(|(?<![\\p{L}\\p{N}_.])\\$?[A-Z]{1,3}(\\$?\\d{1,7}|:\\$?[A-Z]{1,3})(?![\\p{L}\\p{N}_])"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression word(QStringLiteral("\\p{L}"));
    static const QRegularExpression value(QStringLiteral("[\\p{N}\"]"));
    const QString bare = QString(formula).replace(text, QStringLiteral("\""));
    return !sign.match(bare).hasMatch() &&
           (uses.match(bare).hasMatch() || (value.match(bare).hasMatch() && !word.match(bare).hasMatch()));
}

QString sheetName(QString name) {
    static const QRegularExpression forbidden(QStringLiteral("[\\[\\]:*?/\\\\\\x00-\\x1f]"));
    name = name.replace(forbidden, QStringLiteral(" ")).simplified().left(31).trimmed();
    while (name.startsWith(QLatin1Char('\'')))
        name.remove(0, 1);
    while (name.endsWith(QLatin1Char('\'')))
        name.chop(1);
    return name;
}

QString sheetCalled(const QString& name, const QStringList& sheets) {
    const QString wanted = sheetName(name).toCaseFolded();
    if (wanted.isEmpty())
        return {};
    QStringList near;
    for (const QString& sheet : sheets) {
        const QString have = sheet.toCaseFolded();
        if (have == wanted)
            return sheet;
        if (wanted.size() > 2 && (have.contains(wanted) || (have.size() > 2 && wanted.contains(have))))
            near.append(sheet);
    }
    if (near.size() == 1)
        return near.first();
    static const QRegularExpression numbered(QStringLiteral("^\\p{L}+ ?(\\d{1,3})$"));
    const int n = numbered.match(wanted).captured(1).toInt();
    return n >= 1 && n <= sheets.size() ? sheets.at(n - 1) : QString();
}

QString quotedSheets(const QString& formula, const QStringList& sheets) {
    static const QRegularExpression simple(QStringLiteral("^[\\p{L}_][\\p{L}\\p{N}_.]*$"));
    static const QRegularExpression quoted(QStringLiteral("\\G'((?:[^']|'')+)'!")), bare(QStringLiteral("\\G([\\p{L}\\p{N}_.]+)!"));
    const auto written = [](const QString& sheet) {
        return simple.match(sheet).hasMatch() ? QString(sheet + QLatin1Char('!'))
                                              : QLatin1Char('\'') + QString(sheet).replace(QLatin1Char('\''), QLatin1String("''")) + QLatin1String("'!");
    };
    // La más larga primero: «Gastos de 2026» antes que «2026».
    QStringList byLength = sheets;
    std::sort(byLength.begin(), byLength.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
    QString out;
    for (qsizetype at = 0; at < formula.size();) {
        const QChar c = formula.at(at);
        const bool starts = at == 0 || !(formula.at(at - 1).isLetterOrNumber() || formula.at(at - 1) == QLatin1Char('_'));
        const auto whole = std::find_if(byLength.cbegin(), byLength.cend(), [&](const QString& sheet) {
            return starts && QStringView(formula).mid(at).startsWith(sheet + QLatin1Char('!'), Qt::CaseInsensitive);
        });
        if (whole != byLength.cend()) {
            out += written(*whole);
            at += whole->size() + 1;
            continue;
        }
        QRegularExpressionMatch match = quoted.match(formula, at);
        if (!match.hasMatch() && starts)
            match = bare.match(formula, at);
        if (match.hasMatch()) {
            const QString sheet = sheetCalled(match.captured(1).replace(QLatin1String("''"), QLatin1String("'")), sheets);
            out += sheet.isEmpty() ? match.captured(0) : written(sheet);
            at = match.capturedEnd();
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            const qsizetype end = formula.indexOf(c, at + 1);
            const qsizetype next = end < 0 ? formula.size() : end + 1;
            out += QStringView(formula).mid(at, next - at);
            at = next;
            continue;
        }
        out += c;
        ++at;
    }
    return out;
}

QString missingSheet(const QString& formula, const QStringList& sheets) {
    static const QRegularExpression text(QStringLiteral("\"[^\"]*\""));
    static const QRegularExpression sheet(QStringLiteral("(?:'((?:[^']|'')+)'|([\\p{L}\\p{N}_.]+))!"));
    const QString bare = QString(formula).remove(text);
    for (auto it = sheet.globalMatch(bare); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const QString name = match.captured(1).replace(QLatin1String("''"), QLatin1String("'")) + match.captured(2);
        if (sheetCalled(name, sheets).isEmpty())
            return name;
    }
    return {};
}

QList<Reference> references(const QString& written, int own, const QStringList& sheets) {
    static const QRegularExpression text(QStringLiteral("\"[^\"]*\""));
    // Una celda, un trozo o columnas enteras, con su hoja delante si la lleva.
    static const QRegularExpression used(
        QStringLiteral("(?:(?:'((?:[^']|'')+)'|([\\p{L}\\p{N}_.]+))!)?(?<![\\p{L}\\p{N}_.])"
                       "(?:\\$?([A-Z]{1,3})\\$?(\\d{1,7})(?::\\$?([A-Z]{1,3})\\$?(\\d{1,7}))?|\\$?([A-Z]{1,3}):\\$?([A-Z]{1,3}))"
                       "(?![\\p{L}\\p{N}_.(!])"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression before(QStringLiteral("[-+*/^]\\s*$")), after(QStringLiteral("^\\s*[-+*/^%]"));
    const QString formula = QString(written).replace(text, QStringLiteral("\"\""));
    QList<Reference> out;
    for (auto it = used.globalMatch(formula); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const QString name = match.captured(1).replace(QLatin1String("\'\'"), QLatin1String("\'")) + match.captured(2);
        Reference ref;
        ref.sheet = own;
        if (!name.isEmpty()) {
            const auto same = std::find_if(sheets.cbegin(), sheets.cend(), [&](const QString& s) {
                return s.compare(name, Qt::CaseInsensitive) == 0;
            });
            if (same == sheets.cend())
                continue;
            ref.sheet = int(same - sheets.cbegin());
        }
        const bool whole = match.captured(3).isEmpty();
        const bool area = whole || !match.captured(5).isEmpty();
        const auto column = [&](int group) { return columnOf(match.captured(group).toUpper() + QLatin1Char('1')); };
        ref.left = column(whole ? 7 : 3);
        ref.right = whole ? column(8) : area ? column(5) : ref.left;
        ref.top = whole ? 0 : match.captured(4).toInt() - 1;
        ref.bottom = whole ? 1 << 20 : area ? match.captured(6).toInt() - 1 : ref.top;
        if (ref.left > ref.right)
            std::swap(ref.left, ref.right);
        if (ref.top > ref.bottom)
            std::swap(ref.top, ref.bottom);
        ref.text = match.captured(0);
        ref.counted = !area && (before.match(formula.left(match.capturedStart())).hasMatch() ||
                                after.match(formula.mid(match.capturedEnd())).hasMatch());
        out.append(ref);
    }
    return out;
}

QList<FormulaCell> circularCells(const QList<FormulaCell>& cells, const QStringList& sheets) {
    using Key = std::tuple<int, int, int>;
    QMap<Key, int> at;
    for (int i = 0; i < cells.size(); ++i)
        at.insert({cells.at(i).sheet, cells.at(i).row, cells.at(i).column}, i);

    QList<QList<int>> uses(cells.size()), usedBy(cells.size());
    for (int i = 0; i < cells.size(); ++i) {
        QSet<int> found;
        for (const Reference& ref : references(cells.at(i).formula, cells.at(i).sheet, sheets)) {
            // Lo que sea menos mirar: el trozo o todas las fórmulas.
            if (qint64(ref.right - ref.left + 1) * (ref.bottom - ref.top + 1) <= cells.size()) {
                for (int r = ref.top; r <= ref.bottom; ++r)
                    for (int c = ref.left; c <= ref.right; ++c)
                        if (const auto hit = at.constFind({ref.sheet, r, c}); hit != at.cend())
                            found.insert(*hit);
            } else {
                for (int j = 0; j < cells.size(); ++j)
                    if (const FormulaCell& f = cells.at(j); f.sheet == ref.sheet && f.row >= ref.top && f.row <= ref.bottom &&
                                                            f.column >= ref.left && f.column <= ref.right)
                        found.insert(j);
            }
        }
    uses[i] = QList<int>(found.cbegin(), found.cend());
        for (const int j : std::as_const(uses[i]))
            usedBy[j].append(i);
    }
    // Se quita la que ya se puede calcular, y luego la que nadie de las que quedan
    // usa: solo queda el círculo. Sin recursión: un saldo puede encadenar miles.
    QList<bool> out(cells.size(), false);
    const auto peel = [&](const QList<QList<int>>& needs, const QList<QList<int>>& gives) {
        QList<int> left(cells.size(), 0), ready;
        for (int i = 0; i < cells.size(); ++i) {
            for (const int j : needs.at(i))
                left[i] += !out.at(j);
            if (!out.at(i) && left.at(i) == 0)
                ready.append(i);
        }
        while (!ready.isEmpty()) {
            const int i = ready.takeLast();
            out[i] = true;
            for (const int j : gives.at(i))
                if (!out.at(j) && --left[j] == 0)
                    ready.append(j);
        }
    };
    peel(uses, usedBy);
    peel(usedBy, uses);
    QList<FormulaCell> circular;
    for (int i = 0; i < cells.size(); ++i)
        if (!out.at(i))
            circular.append(cells.at(i));
    return circular;
}

}
