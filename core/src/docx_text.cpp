#include "office_text.hpp"

#include <QStringList>
#include <QXmlStreamReader>

#include "hexcore/document.hpp"

// El texto de un Word, en Markdown: títulos, párrafos, listas con su número (el
// «3.2» de una cláusula no está escrito, lo pone Word), tablas, enlaces y notas
// al pie. Lo borrado con control de cambios no sale; lo añadido, sí.

namespace hexcore::detail {

namespace {

// Hasta dónde se entra: un documento de verdad no llega ni a la mitad.
const int kMaxDepth = 200;

QString roman(int n) {
    static const QPair<int, const char*> parts[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"},
                                                    {90, "xc"},  {50, "l"},   {40, "xl"}, {10, "x"},   {9, "ix"},
                                                    {5, "v"},    {4, "iv"},   {1, "i"}};
    QString out;
    if (n <= 0 || n > 3999)
        return QString::number(n);
    for (const auto& [value, text] : parts)
        for (; n >= value; n -= value)
            out += QLatin1String(text);
    return out;
}

QString letters(int n) {
    // Word sigue con «aa», «bb»… y no como las columnas de Excel.
    return n <= 0 || n > 26 * 20 ? QString::number(n)
                                 : QString((n - 1) / 26 + 1, QChar(u'a' + (n - 1) % 26));
}

QString numeral(int n, const QString& format) {
    if (format == QLatin1String("lowerLetter"))
        return letters(n);
    if (format == QLatin1String("upperLetter"))
        return letters(n).toUpper();
    if (format == QLatin1String("lowerRoman"))
        return roman(n);
    if (format == QLatin1String("upperRoman"))
        return roman(n).toUpper();
    if (format == QLatin1String("decimalZero") && n < 10)
        return QLatin1Char('0') + QString::number(n);
    return QString::number(n);
}

class Docx {
public:
    Docx(OfficePackage& package, const QString& main) : m_package(package), m_main(main) {
        m_links = package.links(main);
        for (const OfficePackage::Link& link : std::as_const(m_links)) {
            if (link.type == QLatin1String("styles"))
                readStyles(package.part(link.target));
            else if (link.type == QLatin1String("numbering"))
                readNumbering(package.part(link.target));
        }
    }

    QString text() {
        QString out;
        QXmlStreamReader xml(m_package.part(m_main));
        if (xml.readNextStartElement())
            blocks(xml, out, 0);
        notes(QStringLiteral("footnotes"), QString(), out);
        notes(QStringLiteral("endnotes"), QStringLiteral("e"), out);
        return out.trimmed();
    }

private:
    struct Level {
        QString format = QStringLiteral("decimal");
        QString label;
        int start = 1;
    };
    struct List {
        QString shape;
        QHash<int, int> starts;
    };
    struct Style {
        QString base;
        int heading = -1;   // 1 a 9; 0, que no lo es; -1, lo que diga su base
        QString list;
        int level = -1;
    };

    void readStyles(const QByteArray& bytes) {
        QXmlStreamReader xml(bytes);
        Style style;
        QString id;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isEndElement() && xml.name() == QLatin1String("style") && !id.isEmpty()) {
                m_styles.insert(id, style);
                id.clear();
            }
            if (!xml.isStartElement())
                continue;
            const QStringView name = xml.name();
            if (name == QLatin1String("style")) {
                style = {};
                id = attribute(xml, "type") == QLatin1String("paragraph") ? attribute(xml, "styleId") : QString();
            } else if (id.isEmpty()) {
                continue;
            } else if (name == QLatin1String("name")) {
                // El nombre de dentro va en inglés, sea cual sea el idioma de Word.
                const QString called = attribute(xml, "val").toLower();
                if (called.startsWith(QLatin1String("heading ")))
                    style.heading = called.mid(8).toInt();
                else if (called == QLatin1String("title"))
                    style.heading = 1;
            } else if (name == QLatin1String("basedOn")) {
                style.base = attribute(xml, "val");
            } else if (name == QLatin1String("outlineLvl") && style.heading < 0) {
                const int level = attribute(xml, "val").toInt();
                style.heading = level < 9 ? level + 1 : 0;
            } else if (name == QLatin1String("numId")) {
                style.list = attribute(xml, "val");
            } else if (name == QLatin1String("ilvl")) {
                style.level = attribute(xml, "val").toInt();
            }
        }
    }

    void readNumbering(const QByteArray& bytes) {
        QXmlStreamReader xml(bytes);
        QString shape, list;
        int level = 0;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isEndElement() && xml.name() == QLatin1String("abstractNum"))
                shape.clear();
            else if (xml.isEndElement() && xml.name() == QLatin1String("num"))
                list.clear();
            if (!xml.isStartElement())
                continue;
            const QStringView name = xml.name();
            const QString value = attribute(xml, "val");
            if (name == QLatin1String("abstractNum")) {
                shape = attribute(xml, "abstractNumId");
            } else if (name == QLatin1String("num")) {
                list = attribute(xml, "numId");
            } else if (name == QLatin1String("lvl") || name == QLatin1String("lvlOverride")) {
                level = attribute(xml, "ilvl").toInt();
            } else if (!shape.isEmpty()) {
                Level& l = m_shapes[shape][level];
                if (name == QLatin1String("start"))
                    l.start = value.toInt();
                else if (name == QLatin1String("numFmt"))
                    l.format = value;
                else if (name == QLatin1String("lvlText"))
                    l.label = value;
            } else if (!list.isEmpty()) {
                if (name == QLatin1String("abstractNumId"))
                    m_lists[list].shape = value;
                else if (name == QLatin1String("startOverride"))
                    m_lists[list].starts.insert(level, value.toInt());
            }
        }
    }

    // Lo que un estilo no dice lo dice el estilo del que sale.
    Style styleOf(QString id) const {
        Style out;
        for (int i = 0; i < 20 && !id.isEmpty(); ++i) {
            const Style style = m_styles.value(id);
            if (out.heading < 0)
                out.heading = style.heading;
            if (out.list.isEmpty())
                out.list = style.list;
            if (out.level < 0)
                out.level = style.level;
            id = style.base;
        }
        return out;
    }

    // Lo que Word pone delante de un elemento de lista: «- », «3.2 », «b) ».
    QString marker(const QString& list, int level) {
        const auto found = m_lists.constFind(list);
        if (found == m_lists.constEnd())
            return {};
        const QHash<int, Level>& shape = m_shapes[found->shape];
        const Level here = shape.value(level);
        if (here.format == QLatin1String("none"))
            return {};
        if (here.format == QLatin1String("bullet"))
            return QStringLiteral("- ");
        QHash<int, int>& counts = m_counts[found->shape];
        if (!m_started.contains(list)) {
            m_started.append(list);
            for (auto it = found->starts.cbegin(); it != found->starts.cend(); ++it)
                counts.insert(it.key(), it.value() - 1);
        }
        counts[level] = counts.contains(level) ? counts.value(level) + 1 : here.start;
        for (int below = level + 1; below < 9; ++below)
            counts.remove(below);
        QString label = here.label.isEmpty() ? QStringLiteral("%%1.").arg(level + 1) : here.label;
        for (int i = 8; i >= 0; --i)
            label.replace(QStringLiteral("%%1").arg(i + 1),
                          numeral(counts.value(i, shape.value(i).start), shape.value(i).format));
        return label.trimmed() + QLatin1Char(' ');
    }

    // Los párrafos y las tablas de dentro de un elemento.
    void blocks(QXmlStreamReader& xml, QString& out, int depth) {
        while (xml.readNextStartElement()) {
            const QStringView name = xml.name();
            if (out.size() > kDocumentMaxChars || depth > kMaxDepth || left(name))
                xml.skipCurrentElement();
            else if (name == QLatin1String("p"))
                paragraph(xml, out, depth + 1);
            else if (name == QLatin1String("tbl"))
                table(xml, out, depth + 1);
            else
                blocks(xml, out, depth + 1);
        }
    }

    // Lo que no es texto del documento, o lo repite.
    static bool left(QStringView name) {
        return name == QLatin1String("del") || name == QLatin1String("moveFrom") || name == QLatin1String("Fallback") ||
               name == QLatin1String("rPr") || name == QLatin1String("sectPr") || name == QLatin1String("sdtPr") ||
               name == QLatin1String("tblPr") || name == QLatin1String("tblGrid");
    }

    void paragraph(QXmlStreamReader& xml, QString& out, int depth) {
        Inline line;
        inside(xml, line, depth);
        const Style style = styleOf(line.style);
        const int heading = line.heading >= 0 ? line.heading : qMax(0, style.heading);
        const QString list = line.list.isEmpty() ? style.list : line.list;
        const int level = qBound(0, line.level >= 0 ? line.level : style.level, 8);
        const QString text = line.text.trimmed();
        if (text.isEmpty())
            return;
        // Un numId 0 quita la lista que ponía el estilo.
        const QString mark = list.isEmpty() || list == QLatin1String("0") ? QString() : marker(list, level);
        const bool item = !mark.isEmpty() && heading == 0;
        if (!out.isEmpty())
            out += item && m_inList ? QStringLiteral("\n") : QStringLiteral("\n\n");
        m_inList = item;
        if (heading > 0)
            out += QString(qMin(heading, 6), QLatin1Char('#')) + QLatin1Char(' ') + mark + text.simplified();
        else
            out += QString(item ? level * 2 : 0, QLatin1Char(' ')) + mark + text;
    }

    struct Inline {
        QString text;
        QString style;
        QString list;
        int level = -1;
        int heading = -1;
        QString image;   // lo que dice de la imagen quien la puso
    };

    void inside(QXmlStreamReader& xml, Inline& line, int depth) {
        while (xml.readNextStartElement()) {
            const QStringView name = xml.name();
            if (depth > kMaxDepth || left(name)) {
                xml.skipCurrentElement();
            } else if (name == QLatin1String("t")) {
                line.text += xml.readElementText(QXmlStreamReader::IncludeChildElements);
            } else if (name == QLatin1String("pPr")) {
                properties(xml, line);
            } else if (name == QLatin1String("tab")) {
                line.text += QLatin1Char('\t');
                xml.skipCurrentElement();
            } else if (name == QLatin1String("br") || name == QLatin1String("cr")) {
                line.text += QLatin1Char('\n');
                xml.skipCurrentElement();
            } else if (name == QLatin1String("noBreakHyphen")) {
                line.text += QLatin1Char('-');
                xml.skipCurrentElement();
            } else if (name == QLatin1String("footnoteReference") || name == QLatin1String("endnoteReference")) {
                const QString id = (name.startsWith(QLatin1Char('e')) ? QStringLiteral("e") : QString()) + attribute(xml, "id");
                m_noted.append(id);
                line.text += QStringLiteral("[^%1]").arg(id);
                xml.skipCurrentElement();
            } else if (name == QLatin1String("docPr")) {
                line.image = attribute(xml, "descr").simplified().left(200);
                xml.skipCurrentElement();
            } else if (name == QLatin1String("pic") || name == QLatin1String("imagedata")) {
                line.text += line.image.isEmpty() ? QStringLiteral("[image]") : QStringLiteral("[image: %1]").arg(line.image);
                line.image.clear();
                xml.skipCurrentElement();
            } else if (name == QLatin1String("hyperlink")) {
                const OfficePackage::Link link = m_links.value(attribute(xml, "id"));
                const qsizetype from = line.text.size();
                inside(xml, line, depth + 1);
                const QString shown = line.text.mid(from);
                if (link.outside && !shown.trimmed().isEmpty() && !link.target.contains(shown.trimmed()))
                    line.text = line.text.left(from) + QStringLiteral("[%1](%2)").arg(shown, link.target);
            } else if (name == QLatin1String("txbxContent")) {
                // Un cuadro de texto, anclado en medio de un párrafo.
                QString box;
                const bool inList = std::exchange(m_inList, false);
                blocks(xml, box, depth + 1);
                m_inList = inList;
                if (!box.isEmpty())
                    line.text += QLatin1Char('\n') + box + QLatin1Char('\n');
            } else {
                inside(xml, line, depth + 1);
            }
        }
    }

    static void properties(QXmlStreamReader& xml, Inline& line) {
        // Lo de los cambios de formato guarda cómo era antes.
        while (xml.readNextStartElement()) {
            const QStringView name = xml.name();
            if (name == QLatin1String("numPr")) {
                while (xml.readNextStartElement()) {
                    if (xml.name() == QLatin1String("ilvl"))
                        line.level = attribute(xml, "val").toInt();
                    else if (xml.name() == QLatin1String("numId"))
                        line.list = attribute(xml, "val");
                    xml.skipCurrentElement();
                }
                continue;
            }
            if (name == QLatin1String("pStyle"))
                line.style = attribute(xml, "val");
            else if (name == QLatin1String("outlineLvl"))
                line.heading = attribute(xml, "val").toInt() < 9 ? attribute(xml, "val").toInt() + 1 : 0;
            xml.skipCurrentElement();
        }
    }

    void table(QXmlStreamReader& xml, QString& out, int depth) {
        QList<QStringList> rows;
        this->rows(xml, rows, depth);
        qsizetype columns = 0;
        for (const QStringList& row : std::as_const(rows))
            columns = qMax(columns, row.size());
        if (columns == 0)
            return;
        if (!out.isEmpty())
            out += QLatin1String("\n\n");
        // Un cuadro de una sola celda es un recuadro, no una tabla.
        m_inList = false;
        if (columns == 1 && rows.size() == 1) {
            out += rows.first().first();
            return;
        }
        for (qsizetype r = 0; r < rows.size(); ++r) {
            QStringList row = rows.at(r);
            row.resize(columns);
            out += QStringLiteral("| ") + row.join(QStringLiteral(" | ")) + QStringLiteral(" |");
            if (r == 0)
                out += QStringLiteral("\n|") + QStringLiteral("---|").repeated(columns);
            if (r + 1 < rows.size())
                out += QLatin1Char('\n');
        }
    }

    void rows(QXmlStreamReader& xml, QList<QStringList>& rows, int depth) {
        while (xml.readNextStartElement()) {
            if (depth > kMaxDepth || left(xml.name())) {
                xml.skipCurrentElement();
            } else if (xml.name() == QLatin1String("tr")) {
                rows.append(QStringList());
                cells(xml, rows.last(), depth + 1);
            } else {
                this->rows(xml, rows, depth + 1);
            }
        }
    }

    void cells(QXmlStreamReader& xml, QStringList& row, int depth) {
        while (xml.readNextStartElement()) {
            if (depth > kMaxDepth || left(xml.name())) {
                xml.skipCurrentElement();
            } else if (xml.name() != QLatin1String("tc")) {
                cells(xml, row, depth + 1);
            } else {
                int span = 1;
                QString text;
                m_inList = false;
                while (xml.readNextStartElement()) {
                    if (xml.name() == QLatin1String("tcPr")) {
                        while (xml.readNextStartElement()) {
                            if (xml.name() == QLatin1String("gridSpan"))
                                span = qBound(1, attribute(xml, "val").toInt(), 64);
                            xml.skipCurrentElement();
                        }
                    } else if (xml.name() == QLatin1String("p")) {
                        paragraph(xml, text, depth + 1);
                    } else if (xml.name() == QLatin1String("tbl")) {
                        table(xml, text, depth + 1);
                    } else if (left(xml.name())) {
                        xml.skipCurrentElement();
                    } else {
                        blocks(xml, text, depth + 1);
                    }
                }
                row.append(cellText(text));
                for (; span > 1; --span)
                    row.append(QString());
            }
        }
    }

    // Las notas a las que se llama en el texto, al final.
    void notes(const QString& type, const QString& prefix, QString& out) {
        QString part;
        for (const OfficePackage::Link& link : std::as_const(m_links))
            if (link.type == type)
                part = link.target;
        if (part.isEmpty() || m_noted.isEmpty())
            return;
        QXmlStreamReader xml(m_package.part(part));
        if (!xml.readNextStartElement())
            return;
        while (xml.readNextStartElement()) {
            const QString id = prefix + attribute(xml, "id");
            QString text;
            if (!m_noted.contains(id) || out.size() > kDocumentMaxChars) {
                xml.skipCurrentElement();
                continue;
            }
            m_inList = false;
            blocks(xml, text, 1);
            if (!text.isEmpty())
                out += QStringLiteral("\n\n[^%1]: %2").arg(id, text.simplified());
        }
    }

    OfficePackage& m_package;
    QString m_main;
    QHash<QString, OfficePackage::Link> m_links;
    QHash<QString, Style> m_styles;
    QHash<QString, QHash<int, Level>> m_shapes;
    QHash<QString, List> m_lists;
    QHash<QString, QHash<int, int>> m_counts;
    QStringList m_started, m_noted;
    bool m_inList = false;
};

}

QString docxText(OfficePackage& package, const QString& main) {
    return Docx(package, main).text();
}

}
