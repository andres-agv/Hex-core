#include "document_content.hpp"
#include "xlsx_cells.hpp"
#include "xlsx_formulas.hpp"
#include "zip_writer.hpp"

#include <QBuffer>
#include <QDateTime>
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
        const QString formula = inEnglish(quotedSheets(source.mid(1).trimmed(), sheets));
        if (meantAsFormula(formula) && soundFormula(formula, sheets)) {
            out.kind = Value::Formula;
            out.text = formula;
            out.shown = QStringLiteral("0000000000");
            return out;
        }
    }
    static const QRegularExpression lineBreak(QStringLiteral("<br\\s*/?>"));
    out.shown = out.text = withoutMarks(source).replace(lineBreak, QStringLiteral("\n"));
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
        name = sheetName(name);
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

QStringList namesOf(const QList<Sheet>& sheets) {
    QStringList names;
    for (const Sheet& sheet : sheets)
        names.append(sheet.name);
    return names;
}

QList<QList<Value>> readRows(const Sheet& sheet, const QStringList& names) {
    QList<QList<Value>> rows;
    for (const QStringList& row : sheet.table.rows) {
        QList<Value> read;
        for (qsizetype c = 0; c < sheet.table.columns.size(); ++c)
            read.append(readCell(row.value(c), names));
        rows.append(read);
    }
    return rows;
}

// El formato de lo que hay en una columna (euros, porcentaje, fecha), para sus
// fórmulas; vacío si no es todo lo mismo. Con más o menos decimales sí lo es.
QString columnFormat(const QList<QList<Value>>& rows, qsizetype column) {
    static const QRegularExpression places(QStringLiteral("\\.0+"));
    QString found;
    for (qsizetype r = 1; r < rows.size(); ++r) {
        const Value& value = rows.at(r).at(column);
        if (value.kind != Value::Number)
            continue;
        const QString& format = value.look.format;
        if (format.isEmpty() || (!found.isEmpty() && QString(found).remove(places) != QString(format).remove(places)))
            return {};
        if (format.size() > found.size())
            found = format;
    }
    return found;
}

// Contar no da euros, y restar dos fechas da días.
bool keepsFormat(const QString& formula, const QString& format) {
    static const QRegularExpression counts(QStringLiteral("\\b(COUNT[A-Z]*|LEN|MATCH|ROWS?|DAYS?|MONTH|YEAR|TEXT)\\("));
    static const QRegularExpression minus(QStringLiteral("-\\s*[$'A-Z]"), QRegularExpression::CaseInsensitiveOption);
    return !counts.match(formula).hasMatch() && !(format.startsWith(QLatin1String("yyyy")) && minus.match(formula).hasMatch());
}

QByteArray sheetXml(const Sheet& sheet, const QStringList& names, Styles& styles) {
    QString rows;
    QList<int> widths(sheet.table.columns.size(), 6);
    const QList<QList<Value>> cells = readRows(sheet, names);
    QStringList formats;
    for (qsizetype c = 0; c < widths.size(); ++c)
        formats.append(columnFormat(cells, c));
    for (qsizetype r = 0; r < sheet.table.rows.size(); ++r) {
        rows += QStringLiteral("<row r=\"%1\">").arg(r + 1);
        for (qsizetype c = 0; c < widths.size(); ++c) {
            Value value = cells.at(r).at(c);
            if (value.kind == Value::Formula && keepsFormat(value.text, formats.at(c)))
                value.look.format = formats.at(c);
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
    return namesOf(sheetsOf(markdown, title));
}

QString formulaProblems(const QString& markdown, const QString& title) {
    const QList<Sheet> sheets = sheetsOf(markdown, title);
    const QStringList names = namesOf(sheets);
    QList<FormulaCell> cells;
    QStringList problems;
    QSet<int> where;
    const auto tell = [&](int sheet, int row, int column, const QString& formula, const QString& why) {
        where.insert(sheet);
        // Con unas pocas se entiende; las demás suelen ser la misma en otra columna.
        if (problems.size() < 8)
            problems.append(QStringLiteral("- sheet \"%1\", %2%3 (=%4): %5")
                                .arg(names.at(sheet), columnName(column), QString::number(row + 1), formula.left(200), why));
    };
    QList<QList<QList<Value>>> values;
    for (const Sheet& sheet : sheets)
        values.append(readRows(sheet, names));
    // La primera fila es la cabecera: ahí no hay fórmulas.
    for (int i = 0; i < sheets.size(); ++i)
        for (int r = 1; r < values.at(i).size(); ++r)
            for (int c = 0; c < values.at(i).at(r).size(); ++c) {
                const Value& value = values.at(i).at(r).at(c);
                if (value.kind == Value::Formula)
                    cells.append({i, r, c, value.text});
                else if (value.kind == Value::Text && value.text.startsWith(QLatin1Char('=')) && meantAsFormula(value.text.mid(1))) {
                    if (const QString missing = missingSheet(value.text.mid(1), names); missing.isEmpty())
                        tell(i, r, c, value.text.mid(1), QStringLiteral("it is not a formula that Excel understands."));
                    else
                        tell(i, r, c, value.text.mid(1), QStringLiteral("there is no sheet \"%1\" (there are: %2).")
                                                             .arg(missing.left(40), names.join(QStringLiteral(", "))));
                }
            }
    for (const FormulaCell& cell : circularCells(cells, names))
        tell(cell.sheet, cell.row, cell.column, cell.formula, QStringLiteral("it depends on its own cell, so it has no result."));
    for (const FormulaCell& cell : std::as_const(cells))
        for (const Reference& ref : references(cell.formula, cell.sheet, names)) {
            const QList<QList<Value>>& there = values.at(ref.sheet);
            if (ref.top >= there.size() || ref.left >= sheets.at(ref.sheet).table.columns.size()) {
                tell(cell.sheet, cell.row, cell.column, cell.formula, QStringLiteral("%1 is outside the table, there is nothing there.").arg(ref.text));
                break;
            }
            const Value& used = there.at(ref.top).at(ref.left);
            // Un texto que empieza por un número puede ser una fecha, y Excel la entiende.
            if (ref.counted && used.kind == Value::Text && !used.text.isEmpty() && !used.text.at(0).isDigit()) {
                tell(cell.sheet, cell.row, cell.column, cell.formula,
                     QStringLiteral("%1 is the text \"%2\", not a number.").arg(ref.text, used.text.simplified().left(40)));
                break;
            }
        }
    if (problems.isEmpty())
        return {};
    QString out = problems.join(QLatin1Char('\n'));
    // El modelo cuenta mal las filas y las columnas: con lo que hay en cada una se corrige.
    for (int i = 0; i < sheets.size(); ++i) {
        if (!where.contains(i))
            continue;
        QStringList rows;
        for (int r = 0; r < qMin<qsizetype>(sheets.at(i).table.rows.size(), 40); ++r)
            rows.append(QStringLiteral("%1 %2").arg(QString::number(r + 1), withoutMarks(sheets.at(i).table.rows.at(r).value(0)).left(40)));
        QStringList columns;
        for (int c = 0; c < qMin<qsizetype>(sheets.at(i).table.columns.size(), 26); ++c)
            columns.append(QStringLiteral("%1 %2").arg(columnName(c), withoutMarks(sheets.at(i).table.rows.first().value(c)).left(30)));
        out += QStringLiteral("\nRows of \"%1\": %2. Columns: %3.")
                   .arg(names.at(i), rows.join(QStringLiteral(", ")), columns.join(QStringLiteral(", ")));
    }
    return out;
}

QByteArray toXlsx(const QString& markdown, const QString& title) {
    const QList<Sheet> sheets = sheetsOf(markdown, title);
    if (sheets.isEmpty())
        return {};
    const QStringList names = namesOf(sheets);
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
