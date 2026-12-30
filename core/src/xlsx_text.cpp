#include "office_text.hpp"

#include <QDateTime>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QTimeZone>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>

#include "hexcore/document.hpp"
#include "xlsx_cells.hpp"

// El texto de un Excel: cada hoja, una tabla de Markdown con la letra de sus
// columnas y el número de sus filas, para poder hablar de «la C5». Salen los
// valores que Excel dejó calculados, con su fecha o su porcentaje como se ven, y
// detrás las fórmulas.

namespace hexcore::detail {

namespace {

// Cuántas fórmulas se dicen de cada hoja: en una columna de mil, son la misma.
const int kMaxFormulas = 40;

struct Format {
    enum Kind { Plain, Date, Time, DateTime, Duration, Percent };
    Kind kind = Plain;
    QString currency;
};

// Qué enseña un formato de número: solo lo que cambia lo que significa.
Format formatOf(int id, const QString& code) {
    Format out;
    if (code.isEmpty()) {
        if (id == 9 || id == 10)
            out.kind = Format::Percent;
        else if ((id >= 14 && id <= 17) || (id >= 27 && id <= 31) || id == 36 || (id >= 50 && id <= 58))
            out.kind = Format::Date;
        else if ((id >= 18 && id <= 21) || (id >= 32 && id <= 35) || id == 45 || id == 47)
            out.kind = Format::Time;
        else if (id == 22)
            out.kind = Format::DateTime;
        else if (id == 46)
            out.kind = Format::Duration;
        return out;
    }
    static const QRegularExpression currency(QStringLiteral("\\[\\$([^\\-\\]]*)[^\\]]*\\]"));
    static const QRegularExpression symbol(QStringLiteral("[€$£¥]"));
    static const QRegularExpression elapsed(QStringLiteral("\\[(h+|m+|s+)\\]"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression literal(QStringLiteral("\"[^\"]*\"|\\\\.|_.|\\*.|\\[[^\\]]*\\]"));
    QString first = code.section(QLatin1Char(';'), 0, 0);
    if (const auto match = currency.match(first); match.hasMatch())
        out.currency = match.captured(1).trimmed();
    if (out.currency.isEmpty())
        if (const auto match = symbol.match(QString(first).remove(currency)); match.hasMatch())
            out.currency = match.captured(0);
    if (elapsed.match(first).hasMatch()) {
        out.kind = Format::Duration;
        return out;
    }
    first = first.remove(literal).toLower();
    if (first.contains(QLatin1Char('%')))
        out.kind = Format::Percent;
    if (first.contains(QLatin1String("general")))
        return out;
    const bool day = first.contains(QLatin1Char('y')) || first.contains(QLatin1Char('d')) ||
                     first.contains(QStringLiteral("mmm"));
    const bool hour = first.contains(QLatin1Char('h')) || first.contains(QLatin1Char('s'));
    if (day || hour || first == QLatin1String("mm"))
        out.kind = day && hour ? Format::DateTime : hour ? Format::Time : Format::Date;
    return out;
}

// Sin los decimales de más que deja la aritmética binaria.
QString numberText(double value) {
    return QString::number(value, 'g', std::abs(value) >= 1e15 ? 17 : 15);
}

QString valueText(const QString& raw, const Format& format, bool from1904) {
    bool ok = false;
    const double value = raw.toDouble(&ok);
    if (!ok)
        return raw;
    if (format.kind == Format::Percent)
        return QString::number(value * 100, 'g', 12) + QLatin1Char('%');
    if (format.kind == Format::Plain)
        return numberText(value) + (format.currency.isEmpty() ? QString() : QLatin1Char(' ') + format.currency);
    const qint64 seconds = qRound64(value * 86400);
    if (format.kind == Format::Duration || (format.kind == Format::Time && value >= 0 && value < 1)) {
        const QString text = QStringLiteral("%1:%2").arg(seconds / 3600).arg(qAbs(seconds) / 60 % 60, 2, 10, QLatin1Char('0'));
        return seconds % 60 ? text + QStringLiteral(":%1").arg(qAbs(seconds) % 60, 2, 10, QLatin1Char('0')) : text;
    }
    // Excel cree que 1900 fue bisiesto: antes de marzo, un día menos.
    if (value < 0 || value > 2958466)
        return numberText(value);
    const QDate zero = from1904 ? QDate(1904, 1, 1) : QDate(1899, 12, value < 60 ? 31 : 30);
    const QDateTime when = QDateTime(zero, QTime(0, 0), QTimeZone::UTC).addSecs(seconds);
    const bool time = format.kind != Format::Date || when.time() != QTime(0, 0);
    return when.toString(!time                    ? QStringLiteral("yyyy-MM-dd")
                         : when.time().second() ? QStringLiteral("yyyy-MM-dd HH:mm:ss")
                                                  : QStringLiteral("yyyy-MM-dd HH:mm"));
}

class Workbook {
public:
    Workbook(OfficePackage& package, const QString& main) : m_package(package), m_main(main) {}

    QString text() {
        const QHash<QString, OfficePackage::Link> links = m_package.links(m_main);
        for (const OfficePackage::Link& link : links) {
            if (link.type == QLatin1String("styles"))
                readStyles(m_package.part(link.target));
            else if (link.type == QLatin1String("sharedStrings"))
                readStrings(m_package.part(link.target));
        }
        struct Sheet {
            QString name, part;
            bool hidden = false;
        };
        QList<Sheet> sheets;
        QXmlStreamReader xml(m_package.part(m_main));
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement)
                continue;
            if (xml.name() == QLatin1String("workbookPr")) {
                const QString from = attribute(xml, "date1904");
                m_from1904 = from == QLatin1String("1") || from == QLatin1String("true");
            } else if (xml.name() == QLatin1String("sheet")) {
                // Las de gráficos no son «worksheet»: no tienen celdas.
                const OfficePackage::Link link = links.value(attribute(xml, "id"));
                if (link.type == QLatin1String("worksheet"))
                    sheets.append({attribute(xml, "name").simplified(), link.target,
                                   attribute(xml, "state").contains(QLatin1String("idden"))});
            }
        }
        QStringList out;
        qsizetype size = 0;
        bool any = false;
        for (const Sheet& sheet : std::as_const(sheets)) {
            const QString table = size > kDocumentMaxChars ? QStringLiteral("(not read: the workbook is too long)")
                                                           : readSheet(m_package.part(sheet.part));
            any = any || !table.isEmpty();
            out.append(QStringLiteral("## %1%2\n\n%3")
                           .arg(sheet.name, sheet.hidden ? QStringLiteral(" (hidden sheet)") : QString(),
                                table.isEmpty() ? QStringLiteral("(empty)") : table));
            size += out.last().size();
        }
        return any ? out.join(QStringLiteral("\n\n")) : QString();
    }

private:
    struct Cell {
        int column = 0;
        QString text;
    };
    struct Row {
        int number = 0;
        QList<Cell> cells;
    };

    void readStyles(const QByteArray& bytes) {
        QXmlStreamReader xml(bytes);
        QHash<int, QString> codes;
        bool cells = false;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.name() == QLatin1String("cellXfs"))
                cells = xml.isStartElement();
            if (!xml.isStartElement())
                continue;
            if (xml.name() == QLatin1String("numFmt")) {
                codes.insert(attribute(xml, "numFmtId").toInt(), attribute(xml, "formatCode"));
            } else if (cells && xml.name() == QLatin1String("xf")) {
                const int id = attribute(xml, "numFmtId").toInt();
                m_formats.append(formatOf(id, codes.value(id)));
            }
        }
    }

    // Un texto con sus trozos de formato; sin la lectura fonética del japonés.
    static QString richText(QXmlStreamReader& xml) {
        QString text;
        while (xml.readNextStartElement()) {
            if (xml.name() == QLatin1String("t"))
                text += xml.readElementText(QXmlStreamReader::IncludeChildElements);
            else if (xml.name() == QLatin1String("r"))
                while (xml.readNextStartElement()) {
                    if (xml.name() == QLatin1String("t"))
                        text += xml.readElementText(QXmlStreamReader::IncludeChildElements);
                    else
                        xml.skipCurrentElement();
                }
            else
                xml.skipCurrentElement();
        }
        return text;
    }

    void readStrings(const QByteArray& bytes) {
        QXmlStreamReader xml(bytes);
        if (!xml.readNextStartElement())
            return;
        while (xml.readNextStartElement()) {
            if (xml.name() == QLatin1String("si"))
                m_strings.append(richText(xml));
            else
                xml.skipCurrentElement();
        }
    }

    QString readSheet(const QByteArray& bytes) {
        QXmlStreamReader xml(bytes);
        QList<Row> rows;
        QSet<int> used;
        QStringList formulas;
        int moreFormulas = 0;
        qsizetype size = 0;
        bool cut = false;
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement)
                continue;
            if (xml.name() == QLatin1String("row")) {
                const int number = attribute(xml, "r").toInt();
                rows.append(Row{number > 0 ? number : rows.isEmpty() ? 1 : rows.last().number + 1, {}});
                // Una fila vacía detrás de otra no se guarda.
                if (rows.size() > 1 && rows.at(rows.size() - 2).cells.isEmpty())
                    rows.removeAt(rows.size() - 2);
                continue;
            }
            if (xml.name() != QLatin1String("c") || rows.isEmpty())
                continue;
            if (size > kDocumentMaxChars) {
                cut = true;
                break;
            }
            Cell cell;
            const QString where = attribute(xml, "r");
            cell.column = where.isEmpty() ? (rows.last().cells.isEmpty() ? 0 : rows.last().cells.last().column + 1)
                                          : columnOf(where);
            const QString type = attribute(xml, "t");
            const int style = attribute(xml, "s").toInt();
            QString value, formula;
            while (xml.readNextStartElement()) {
                if (xml.name() == QLatin1String("v"))
                    value = xml.readElementText(QXmlStreamReader::IncludeChildElements);
                else if (xml.name() == QLatin1String("f"))
                    formula = xml.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
                else if (xml.name() == QLatin1String("is"))
                    value = richText(xml);
                else
                    xml.skipCurrentElement();
            }
            if (type == QLatin1String("s"))
                cell.text = m_strings.value(value.toInt());
            else if (type == QLatin1String("b"))
                cell.text = value == QLatin1String("1") ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
            else if (type.isEmpty() || type == QLatin1String("n"))
                cell.text = value.isEmpty() ? value : valueText(value, m_formats.value(style), m_from1904);
            else
                cell.text = value;
            if (!formula.isEmpty()) {
                // Quien la escribió no la calculó: lo que hay es la fórmula.
                if (cell.text.isEmpty())
                    cell.text = QLatin1Char('=') + formula;
                else if (formulas.size() < kMaxFormulas)
                    formulas.append(QStringLiteral("%1 =%2").arg(columnName(cell.column) + QString::number(rows.last().number),
                                                                 formula.left(300)));
                else
                    ++moreFormulas;
            }
            cell.text = cellText(cell.text);
            if (cell.text.isEmpty() || cell.column < 0)
                continue;
            used.insert(cell.column);
            size += cell.text.size() + 3;
            rows.last().cells.append(cell);
        }
        if (!rows.isEmpty() && rows.last().cells.isEmpty())
            rows.removeLast();
        if (rows.isEmpty())
            return {};
        QList<int> columns(used.cbegin(), used.cend());
        std::sort(columns.begin(), columns.end());
        QString out = QStringLiteral("| |");
        for (const int column : std::as_const(columns))
            out += QStringLiteral(" %1 |").arg(columnName(column));
        out += QStringLiteral("\n|") + QStringLiteral("---|").repeated(columns.size() + 1);
        for (const Row& row : std::as_const(rows)) {
            QHash<int, QString> cells;
            for (const Cell& cell : row.cells)
                cells.insert(cell.column, cell.text);
            out += QStringLiteral("\n| %1 |").arg(row.number);
            for (const int column : std::as_const(columns)) {
                if (cells.isEmpty())   // de aquí al final, nada
                    break;
                const QString text = cells.take(column);
                out += text.isEmpty() ? QStringLiteral(" |") : QStringLiteral(" %1 |").arg(text);
            }
        }
        if (!formulas.isEmpty()) {
            out += QStringLiteral("\n\nFormulas: ") + formulas.join(QStringLiteral("; "));
            if (moreFormulas > 0)
                out += QStringLiteral("; and %1 more").arg(moreFormulas);
        }
        if (cut)
            out += QStringLiteral("\n\n(the sheet goes on: it was too long to read whole)");
        return out;
    }

    OfficePackage& m_package;
    QString m_main;
    QList<Format> m_formats;
    QStringList m_strings;
    bool m_from1904 = false;
};

}

int columnOf(const QString& cell) {
    int column = 0;
    for (const QChar c : cell) {
        const char16_t letter = c.toUpper().unicode();
        if (letter < u'A' || letter > u'Z')
            break;
        column = column * 26 + (letter - u'A' + 1);
        if (column > 16384)
            return -1;
    }
    return column - 1;
}

QString columnName(int column) {
    QString out;
    for (int n = column + 1; n > 0; n = (n - 1) / 26)
        out.prepend(QChar(u'A' + (n - 1) % 26));
    return out;
}

QString xlsxText(OfficePackage& package, const QString& main) {
    return Workbook(package, main).text();
}

}
