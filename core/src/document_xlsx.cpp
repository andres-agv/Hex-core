#include "document_content.hpp"
#include "xlsx_cells.hpp"
#include "zip_writer.hpp"

#include <QBuffer>
#include <QDateTime>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <optional>

// Un Excel de verdad a partir del Markdown: cada tabla es una hoja, con el nombre
// de su título, y cada celda es lo que parece (número, porcentaje, dinero, fecha,
// fórmula o texto). Con una fórmula mal escrita Excel dice que el fichero está
// dañado, así que la que no convence se queda como texto.

namespace hexcore::detail {

namespace {

QString xml(const QString& text) {
    QString clean;
    clean.reserve(text.size());
    for (const QChar c : text)
        if (c.unicode() >= 0x20 || c == QLatin1Char('\t') || c == QLatin1Char('\n'))
            clean.append(c);
    return clean.toHtmlEscaped();
}

struct Look {
    QString format;   // vacío: el general
    bool bold = false;
    bool header = false;
    bool operator==(const Look&) const = default;
};

struct Value {
    enum Kind { Empty, Text, Number, Formula };
    Kind kind = Empty;
    QString text;     // el texto, el número o la fórmula sin el «=»
    QString shown;    // para el ancho de la columna
    Look look;
};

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
            name = names.value(name, name);
            made += QStringView(piece).mid(from, match.capturedStart() - from);
            made += (recent.contains(name) ? QStringLiteral("_xlfn.") : QString()) + name;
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
    static const QRegularExpression sheet(QStringLiteral("(?:'([^']+)'|([\\p{L}\\p{N}_.]+))!"));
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
        const QString name = match.captured(1) + match.captured(2);
        if (!sheets.contains(name, Qt::CaseInsensitive))
            return false;
    }
    static const QRegularExpression odd(QStringLiteral("[\\[\\]{}|\\\\`~@#?¿¡]"));
    return !odd.match(QString(bare).remove(sheet)).hasMatch() && bare.count(QLatin1Char('\'')) % 2 == 0;
}

// Un número como lo escribe una persona: «1234.5», «1,234.50», «1.234,50», «12,5».
std::optional<QString> plainNumber(QString text) {
    static const QRegularExpression simple(QStringLiteral("^-?(0|[1-9]\\d{0,14})(\\.\\d{1,12})?$"));
    static const QRegularExpression commas(QStringLiteral("^-?[1-9]\\d{0,2}(,\\d{3})+(\\.\\d+)?$"));
    static const QRegularExpression dots(QStringLiteral("^-?[1-9]\\d{0,2}(\\.\\d{3})+,\\d+$|^-?[1-9]\\d{0,2}(\\.\\d{3}){2,}$"));
    static const QRegularExpression decimalComma(QStringLiteral("^-?(0|[1-9]\\d{0,14}),\\d{1,12}$"));
    if (commas.match(text).hasMatch())
        text.remove(QLatin1Char(','));
    else if (dots.match(text).hasMatch())
        text.remove(QLatin1Char('.')).replace(QLatin1Char(','), QLatin1Char('.'));
    else if (decimalComma.match(text).hasMatch())
        text.replace(QLatin1Char(','), QLatin1Char('.'));
    return simple.match(text).hasMatch() ? std::optional(text) : std::nullopt;
}

int decimals(const QString& number) {
    const qsizetype dot = number.indexOf(QLatin1Char('.'));
    return dot < 0 ? 0 : int(number.size() - dot - 1);
}

Value readCell(QString source, const QStringList& sheets) {
    Value out;
    source = source.trimmed();
    static const QRegularExpression strong(QStringLiteral("^\\*\\*(.+)\\*\\*$"));
    if (const auto match = strong.match(source); match.hasMatch() && !match.captured(1).contains(QLatin1String("**"))) {
        out.look.bold = true;
        source = match.captured(1).trimmed();
    }
    if (source.size() > 2 && source.startsWith(QLatin1String("`=")) && source.endsWith(QLatin1Char('`')))
        source = source.mid(1, source.size() - 2);
    if (source.isEmpty())
        return out;
    if (source.startsWith(QLatin1Char('=')) && source.size() > 1) {
        const QString formula = inEnglish(source.mid(1).trimmed());
        if (soundFormula(formula, sheets)) {
            out.kind = Value::Formula;
            out.text = formula;
            out.shown = QStringLiteral("0000000000");
            return out;
        }
    }
    out.shown = out.text = withoutMarks(source).replace(QRegularExpression(QStringLiteral("<br\\s*/?>")), QStringLiteral("\n"));
    out.kind = Value::Text;
    static const QRegularExpression money(QStringLiteral("^(-?)([€$£])\\s?([\\d.,]+)$|^(-?[\\d.,]+)\\s?([€$£])$"));
    static const QRegularExpression percent(QStringLiteral("^(-?[\\d.,]+)\\s?%$"));
    if (const std::optional<QString> number = plainNumber(out.text)) {
        out.kind = Value::Number;
        out.text = *number;
    } else if (const auto match = percent.match(out.text); match.hasMatch()) {
        if (const auto value = plainNumber(match.captured(1))) {
            out.kind = Value::Number;
            out.look.format = decimals(*value) ? QStringLiteral("0.") + QString(decimals(*value), QLatin1Char('0')) + QLatin1Char('%')
                                               : QStringLiteral("0%");
            out.text = QString::number(value->toDouble() / 100, 'g', 15);
        }
    } else if (const auto match = money.match(out.text); match.hasMatch()) {
        const bool before = !match.captured(2).isEmpty();
        if (const auto value = plainNumber(before ? match.captured(1) + match.captured(3) : match.captured(4))) {
            const QString digits = decimals(*value) ? QStringLiteral("#,##0.00") : QStringLiteral("#,##0");
            out.kind = Value::Number;
            out.text = *value;
            out.look.format = before ? QStringLiteral("\"%1\"%2").arg(match.captured(2), digits)
                                     : QStringLiteral("%2\\ \"%1\"").arg(match.captured(5), digits);
        }
    } else {
        QDateTime when = QDateTime::fromString(out.text, QStringLiteral("yyyy-MM-dd"));
        const bool time = !when.isValid();
        if (time)
            when = QDateTime::fromString(QString(out.text).replace(QLatin1Char('T'), QLatin1Char(' ')), QStringLiteral("yyyy-MM-dd HH:mm"));
        // Antes de marzo de 1900 Excel cuenta mal los días.
        if (when.isValid() && when.date() >= QDate(1900, 3, 1)) {
            out.kind = Value::Number;
            out.look.format = time ? QStringLiteral("yyyy\\-mm\\-dd\\ hh:mm") : QStringLiteral("yyyy\\-mm\\-dd");
            out.text = QString::number(double(QDate(1899, 12, 30).daysTo(when.date())) + when.time().msecsSinceStartOfDay() / 86400000.0, 'g', 15);
        }
    }
    return out;
}

// Los estilos que se van usando, cada uno una vez.
class Styles {
public:
    int of(const Look& look) {
        const qsizetype at = m_looks.indexOf(look);
        if (at >= 0)
            return int(at);
        m_looks.append(look);
        return int(m_looks.size()) - 1;
    }

    QByteArray xmlText() const {
        QStringList formats;
        QString cells;
        for (const Look& look : m_looks) {
            int id = 0;
            if (!look.format.isEmpty()) {
                qsizetype at = formats.indexOf(look.format);
                if (at < 0) {
                    at = formats.size();
                    formats.append(look.format);
                }
                id = 164 + int(at);
            }
            const bool strong = look.bold || look.header;
            cells += QStringLiteral("<xf numFmtId=\"%1\" fontId=\"%2\" fillId=\"%3\" borderId=\"%4\" xfId=\"0\" "
                                    "applyNumberFormat=\"1\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" "
                                    "applyAlignment=\"1\"><alignment vertical=\"top\" wrapText=\"1\"/></xf>")
                         .arg(id).arg(strong ? 1 : 0).arg(look.header ? 2 : 0).arg(look.header ? 1 : 0);
        }
        QString numbers;
        for (qsizetype i = 0; i < formats.size(); ++i)
            numbers += QStringLiteral("<numFmt numFmtId=\"%1\" formatCode=\"%2\"/>").arg(164 + i).arg(xml(formats.at(i)));
        if (!formats.isEmpty())
            numbers = QStringLiteral("<numFmts count=\"%1\">%2</numFmts>").arg(formats.size()).arg(numbers);
        return (QStringLiteral(
                    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                    "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">") +
                numbers +
                QStringLiteral(
                    "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font>"
                    "<font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
                    "<fills count=\"3\"><fill><patternFill patternType=\"none\"/></fill>"
                    "<fill><patternFill patternType=\"gray125\"/></fill>"
                    "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFEDEDED\"/></patternFill></fill></fills>"
                    "<borders count=\"2\"><border><left/><right/><top/><bottom/><diagonal/></border>"
                    "<border><left/><right/><top/><bottom style=\"thin\"><color rgb=\"FF9A9A9A\"/></bottom><diagonal/></border>"
                    "</borders><cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>") +
                QStringLiteral("<cellXfs count=\"%1\">").arg(m_looks.size()) + cells +
                QStringLiteral("</cellXfs><cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>"
                               "</styleSheet>"))
            .toUtf8();
    }

private:
    QList<Look> m_looks{Look{}};
};

struct Sheet {
    QString name;
    SourceTable table;
};

// Las hojas: cada tabla, con el último título que tiene encima.
QList<Sheet> sheetsOf(const QString& markdown, const QString& title) {
    static const QRegularExpression heading(QStringLiteral("^\\s{0,3}#{1,6}\\s+(.+?)(?:\\s+#+)?\\s*$"));
    static const QRegularExpression forbidden(QStringLiteral("[\\[\\]:*?/\\\\\\x00-\\x1f]"));
    const QStringList lines = QString(markdown).replace(QStringLiteral("\r\n"), QStringLiteral("\n")).split(QLatin1Char('\n'));
    const QList<SourceTable> tables = findTables(lines);
    QList<Sheet> sheets;
    QStringList used;
    qsizetype from = 0;
    for (const SourceTable& table : tables) {
        QString name;
        for (qsizetype i = table.first - 1; i >= from && name.isEmpty(); --i)
            if (const auto match = heading.match(lines.at(i)); match.hasMatch())
                name = withoutMarks(match.captured(1));
        from = table.last + 1;
        if (name.isEmpty() && tables.size() == 1)
            name = title;
        // Lo que admite Excel: 31 letras, sin estos signos ni una comilla en la punta.
        name = name.replace(forbidden, QStringLiteral(" ")).simplified().left(31).trimmed();
        while (name.startsWith(QLatin1Char('\'')))
            name.remove(0, 1);
        while (name.endsWith(QLatin1Char('\'')))
            name.chop(1);
        if (name.isEmpty())
            name = QStringLiteral("Sheet %1").arg(sheets.size() + 1);
        const QString wanted = name;
        for (int n = 2; used.contains(name, Qt::CaseInsensitive); ++n)
            name = wanted.left(27) + QStringLiteral(" %1").arg(n);
        used.append(name);
        sheets.append({name, table});
    }
    return sheets;
}

QByteArray sheetXml(const Sheet& sheet, const QStringList& names, Styles& styles) {
    QString rows;
    QList<int> widths(sheet.table.columns.size(), 6);
    for (qsizetype r = 0; r < sheet.table.rows.size(); ++r) {
        rows += QStringLiteral("<row r=\"%1\">").arg(r + 1);
        for (qsizetype c = 0; c < widths.size(); ++c) {
            Value value = readCell(sheet.table.rows.at(r).value(c), names);
            if (r == 0) {
                value.look = {QString(), false, true};
                // Una cabecera es un rótulo: «2026» es el año, no una cantidad.
                if (value.kind != Value::Empty)
                    value.kind = Value::Text, value.text = value.shown;
            }
            for (const QString& line : value.shown.split(QLatin1Char('\n')))
                widths[c] = qMax(widths[c], int(qMin<qsizetype>(line.size() + 3, 60)));
            const QString start = QStringLiteral("<c r=\"%1%2\" s=\"%3\"").arg(columnName(int(c))).arg(r + 1).arg(styles.of(value.look));
            switch (value.kind) {
            case Value::Empty: rows += start + QStringLiteral("/>"); break;
            case Value::Number: rows += start + QStringLiteral("><v>") + value.text + QStringLiteral("</v></c>"); break;
            case Value::Formula: rows += start + QStringLiteral("><f>") + xml(value.text) + QStringLiteral("</f></c>"); break;
            case Value::Text:
                rows += start + QStringLiteral(" t=\"inlineStr\"><is><t xml:space=\"preserve\">") + xml(value.text.left(32767)) +
                        QStringLiteral("</t></is></c>");
                break;
            }
        }
        rows += QStringLiteral("</row>");
    }
    QString columns;
    for (qsizetype c = 0; c < widths.size(); ++c)
        columns += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>").arg(c + 1).arg(widths.at(c));
    // La cabecera se queda a la vista al bajar.
    return (QStringLiteral(
                "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetViews>"
                "<sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" state=\"frozen\"/>"
                "</sheetView></sheetViews><cols>") +
            columns + QStringLiteral("</cols><sheetData>") + rows + QStringLiteral("</sheetData></worksheet>"))
        .toUtf8();
}

}

QStringList sheetNames(const QString& markdown, const QString& title) {
    QStringList names;
    for (const Sheet& sheet : sheetsOf(markdown, title))
        names.append(sheet.name);
    return names;
}

QByteArray toXlsx(const QString& markdown, const QString& title) {
    const QList<Sheet> sheets = sheetsOf(markdown, title);
    if (sheets.isEmpty())
        return {};
    const QStringList names = sheetNames(markdown, title);
    const QString header = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n");
    const QString relations = QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships");
    const QString kind = QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.");
    Styles styles;
    QString list, links, types;
    QList<QByteArray> bodies;
    for (qsizetype i = 0; i < sheets.size(); ++i) {
        const QString n = QString::number(i + 1);
        bodies.append(sheetXml(sheets.at(i), names, styles));
        list += QStringLiteral("<sheet name=\"%1\" sheetId=\"%2\" r:id=\"rId%2\"/>").arg(xml(sheets.at(i).name), n);
        links += QStringLiteral("<Relationship Id=\"rId%1\" Type=\"%2/worksheet\" Target=\"worksheets/sheet%1.xml\"/>").arg(n, relations);
        types += QStringLiteral("<Override PartName=\"/xl/worksheets/sheet%1.xml\" ContentType=\"%2worksheet+xml\"/>").arg(n, kind);
    }
    QByteArray bytes;
    QBuffer out(&bytes);
    out.open(QIODevice::WriteOnly);
    ZipWriter zip(&out);
    const auto add = [&](const QString& name, const QString& text) { zip.add(name, (header + text).toUtf8()); };
    add(QStringLiteral("[Content_Types].xml"),
        QStringLiteral("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                       "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                       "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                       "<Override PartName=\"/xl/workbook.xml\" ContentType=\"%1sheet.main+xml\"/>"
                       "<Override PartName=\"/xl/styles.xml\" ContentType=\"%1styles+xml\"/>%2</Types>").arg(kind, types));
    add(QStringLiteral("_rels/.rels"),
        QStringLiteral("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                       "<Relationship Id=\"rId1\" Type=\"%1/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>").arg(relations));
    // Las fórmulas van sin su resultado: Excel las calcula al abrirlo.
    add(QStringLiteral("xl/workbook.xml"),
        QStringLiteral("<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"%1\">"
                       "<sheets>%2</sheets><calcPr calcId=\"191029\" fullCalcOnLoad=\"1\"/></workbook>").arg(relations, list));
    add(QStringLiteral("xl/_rels/workbook.xml.rels"),
        QStringLiteral("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">%2"
                       "<Relationship Id=\"rId%3\" Type=\"%1/styles\" Target=\"styles.xml\"/></Relationships>")
            .arg(relations, links).arg(sheets.size() + 1));
    zip.add(QStringLiteral("xl/styles.xml"), styles.xmlText());
    for (qsizetype i = 0; i < bodies.size(); ++i)
        zip.add(QStringLiteral("xl/worksheets/sheet%1.xml").arg(i + 1), bodies.at(i));
    zip.finish();
    return bytes;
}

}
