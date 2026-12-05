#include "hexcore/document_writer.hpp"

#include <QBrush>
#include <QColor>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QHash>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>

namespace hexcore {

namespace {

// ---- Lo que lleva el documento, leído del Markdown de Qt ----

struct Run {
    QString text;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool code = false;
    QString link;
};

struct Para {
    enum Kind { Normal, Heading, ListItem, Code, Quote, Rule };
    Kind kind = Normal;
    int level = 0;          // de título (1-6) o de lista (0 la de fuera)
    bool ordered = false;
    int number = 0;         // el de su elemento, en una lista numerada
    int list = -1;          // qué lista es, para numerar cada una desde su principio
    int listStart = 1;
    int check = 0;          // casilla: 0 ninguna, 1 sin marcar, 2 marcada
    QList<Run> runs;

    QString plain() const {
        QString text;
        for (const Run& run : runs)
            text += run.text;
        return text;
    }
};

struct Table {
    QList<QList<QList<Para>>> rows;   // filas, celdas, párrafos de cada celda
};

struct Item {
    bool table = false;
    Para para;
    Table grid;
};

QFont documentFont(qreal points) {
    QFont font;
    font.setFamilies({QStringLiteral("Calibri"), QStringLiteral("Carlito"), QStringLiteral("Segoe UI"),
                      QStringLiteral("Arial"), QStringLiteral("Helvetica"), QStringLiteral("DejaVu Sans")});
    font.setPointSizeF(points);
    return font;
}

QStringList monospaceFamilies() {
    return {QStringLiteral("Consolas"), QStringLiteral("Cascadia Mono"), QStringLiteral("DejaVu Sans Mono"),
            QStringLiteral("Liberation Mono"), QStringLiteral("Courier New")};
}

bool isCodeBlock(const QTextBlockFormat& format) {
    return format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage) ||
           format.nonBreakableLines();
}

Para readBlock(const QTextBlock& block, QHash<const QTextList*, int>& lists) {
    Para para;
    const QTextBlockFormat format = block.blockFormat();
    if (format.headingLevel() > 0) {
        para.kind = Para::Heading;
        para.level = qBound(1, format.headingLevel(), 6);
    } else if (QTextList* list = block.textList()) {
        para.kind = Para::ListItem;
        const QTextListFormat listFormat = list->format();
        para.level = qMax(0, listFormat.indent() - 1);
        para.ordered = listFormat.style() <= QTextListFormat::ListDecimal;
        para.listStart = qMax(1, listFormat.start());
        para.number = para.listStart + list->itemNumber(block);
        if (!lists.contains(list))
            lists.insert(list, int(lists.size()));
        para.list = lists.value(list);
        if (format.marker() == QTextBlockFormat::MarkerType::Unchecked)
            para.check = 1;
        else if (format.marker() == QTextBlockFormat::MarkerType::Checked)
            para.check = 2;
    } else if (isCodeBlock(format)) {
        para.kind = Para::Code;
    } else if (format.intProperty(QTextFormat::BlockQuoteLevel) > 0) {
        para.kind = Para::Quote;
    } else if (format.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
        para.kind = Para::Rule;
    }
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid())
            continue;
        const QTextCharFormat chars = fragment.charFormat();
        Run run;
        run.text = fragment.text();
        run.text.remove(QChar::ObjectReplacementCharacter);   // imágenes: no se traen
        if (run.text.isEmpty())
            continue;
        run.bold = chars.fontWeight() >= QFont::DemiBold;
        run.italic = chars.fontItalic();
        run.strike = chars.fontStrikeOut();
        run.code = chars.fontFixedPitch() || para.kind == Para::Code;
        if (chars.isAnchor() && !chars.anchorHref().isEmpty())
            run.link = chars.anchorHref();
        else
            run.underline = chars.fontUnderline();
        para.runs.append(run);
    }
    return para;
}

QList<Para> readCell(const QTextTableCell& cell, QHash<const QTextList*, int>& lists) {
    QList<Para> paragraphs;
    for (auto it = cell.begin(); !it.atEnd(); ++it)
        if (it.currentBlock().isValid())
            paragraphs.append(readBlock(it.currentBlock(), lists));
    return paragraphs;
}

// Los bloques y las tablas de un marco, en orden; los marcos que no son tablas
// (las citas, por ejemplo) se recorren por dentro.
void readFrame(QTextFrame* root, QList<Item>& items, QHash<const QTextList*, int>& lists) {
    for (auto it = root->begin(); !it.atEnd(); ++it) {
        if (QTextFrame* frame = it.currentFrame()) {
            if (auto* table = qobject_cast<QTextTable*>(frame)) {
                Item item;
                item.table = true;
                for (int r = 0; r < table->rows(); ++r) {
                    QList<QList<Para>> row;
                    for (int c = 0; c < table->columns(); ++c)
                        row.append(readCell(table->cellAt(r, c), lists));
                    item.grid.rows.append(row);
                }
                items.append(item);
            } else {
                readFrame(frame, items, lists);
            }
            continue;
        }
        const QTextBlock block = it.currentBlock();
        if (!block.isValid())
            continue;
        Item item;
        item.para = readBlock(block, lists);
        // Los párrafos vacíos sobran (Word ya separa los párrafos), salvo una raya
        // o una línea en blanco dentro del código.
        if (item.para.runs.isEmpty() && item.para.kind != Para::Rule && item.para.kind != Para::Code)
            continue;
        items.append(item);
    }
}

QList<Item> readDocument(const QString& markdown) {
    QTextDocument document;
    document.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub |
                                                                   QTextDocument::MarkdownNoHTML));
    QList<Item> items;
    QHash<const QTextList*, int> lists;
    readFrame(document.rootFrame(), items, lists);
    return items;
}

// ---- Texto plano ----

QString checkMark(int check) {
    return check == 1 ? QStringLiteral("[ ] ") : check == 2 ? QStringLiteral("[x] ") : QString();
}

QString plainLine(const Para& para) {
    QString text;
    for (const Run& run : para.runs) {
        text += run.text;
        if (!run.link.isEmpty() && run.link != run.text && !run.link.startsWith(QLatin1Char('#')))
            text += QStringLiteral(" (%1)").arg(run.link);
    }
    text.replace(QChar::LineSeparator, QLatin1Char('\n'));
    return text;
}

QString toPlainText(const QList<Item>& items) {
    QStringList out;
    Para::Kind previous = Para::Normal;
    int topList = -1;   // la lista de fuera del último elemento de lista
    bool first = true;
    for (const Item& item : items) {
        if (item.table) {
            if (!first)
                out.append(QString());
            for (const auto& row : item.grid.rows) {
                QStringList cells;
                for (const auto& cell : row) {
                    QStringList parts;
                    for (const Para& para : cell)
                        parts.append(plainLine(para).simplified());
                    cells.append(parts.join(QLatin1Char(' ')));
                }
                out.append(cells.join(QStringLiteral(" | ")));
            }
            previous = Para::Normal;
            first = false;
            continue;
        }
        const Para& para = item.para;
        const QString text = plainLine(para);
        // Una línea en blanco entre bloques, no entre las líneas de un mismo
        // código ni entre los elementos de una lista.
        const bool together = (para.kind == Para::Code && previous == Para::Code) ||
                              (para.kind == Para::ListItem && previous == Para::ListItem &&
                               (para.level > 0 || para.list == topList));
        if (para.kind == Para::ListItem && para.level == 0)
            topList = para.list;
        if (!first && !together)
            out.append(QString());
        switch (para.kind) {
        case Para::Heading:
            out.append(text);
            if (para.level <= 2)
                out.append(QString(qMin<qsizetype>(qMax<qsizetype>(text.size(), 3), 80),
                                   para.level == 1 ? QLatin1Char('=') : QLatin1Char('-')));
            break;
        case Para::ListItem: {
            const QString indent(para.level * 3, QLatin1Char(' '));
            const QString marker = para.ordered ? QStringLiteral("%1. ").arg(para.number) : QStringLiteral("- ");
            out.append(indent + marker + checkMark(para.check) + text);
            break;
        }
        case Para::Code:
            for (const QString& line : text.split(QLatin1Char('\n')))
                out.append(QStringLiteral("    ") + line);
            break;
        case Para::Quote:
            for (const QString& line : text.split(QLatin1Char('\n')))
                out.append(QStringLiteral("> ") + line);
            break;
        case Para::Rule:
            out.append(QString(40, QLatin1Char('-')));
            break;
        case Para::Normal:
            out.append(text);
            break;
        }
        previous = para.kind;
        first = false;
    }
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

// ---- Word (docx) ----

QString xml(QString text) {
    text.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    text.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    text.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    text.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
    // Los caracteres de control no valen en XML.
    QString clean;
    clean.reserve(text.size());
    for (const QChar c : std::as_const(text))
        if (c.unicode() >= 0x20 || c == QLatin1Char('\t') || c == QLatin1Char('\n'))
            clean.append(c);
    return clean;
}

class DocxBody {
public:
    QString body;
    QStringList links;       // las direcciones de los enlaces, en orden (rId100, rId101…)
    // Las listas numeradas y con viñetas, cada una con su número en numbering.xml.
    QHash<int, int> numbering;   // lista → numId
    QList<QPair<bool, int>> nums;   // por numId-1: numerada, y desde qué número

    void run(const Run& r, bool inCode) {
        QString props;
        if (r.bold)
            props += QStringLiteral("<w:b/>");
        if (r.italic)
            props += QStringLiteral("<w:i/>");
        if (r.strike)
            props += QStringLiteral("<w:strike/>");
        if (r.underline)
            props += QStringLiteral("<w:u w:val=\"single\"/>");
        if (r.code && !inCode)
            props += QStringLiteral("<w:rStyle w:val=\"CodeChar\"/>");
        if (!r.link.isEmpty())
            props = QStringLiteral("<w:rStyle w:val=\"Hyperlink\"/>") + props;
        QString content;
        const QStringList lines = QString(r.text).replace(QChar::LineSeparator, QLatin1Char('\n')).split(QLatin1Char('\n'));
        for (qsizetype i = 0; i < lines.size(); ++i) {
            if (i > 0)
                content += QStringLiteral("<w:br/>");
            const QStringList tabs = lines.at(i).split(QLatin1Char('\t'));
            for (qsizetype t = 0; t < tabs.size(); ++t) {
                if (t > 0)
                    content += QStringLiteral("<w:tab/>");
                if (!tabs.at(t).isEmpty())
                    content += QStringLiteral("<w:t xml:space=\"preserve\">%1</w:t>").arg(xml(tabs.at(t)));
            }
        }
        const QString element = QStringLiteral("<w:r>%1%2</w:r>")
                                    .arg(props.isEmpty() ? QString() : QStringLiteral("<w:rPr>%1</w:rPr>").arg(props),
                                         content);
        if (r.link.isEmpty() || r.link.startsWith(QLatin1Char('#'))) {
            body += element;
            return;
        }
        links.append(r.link);
        body += QStringLiteral("<w:hyperlink r:id=\"rId%1\" w:history=\"1\">%2</w:hyperlink>")
                    .arg(99 + links.size())
                    .arg(element);
    }

    void paragraph(const Para& para, bool header = false) {
        QString props;
        switch (para.kind) {
        case Para::Heading:
            props = QStringLiteral("<w:pStyle w:val=\"Heading%1\"/>").arg(para.level);
            break;
        case Para::ListItem: {
            if (!numbering.contains(para.list)) {
                nums.append({para.ordered, para.listStart});
                numbering.insert(para.list, int(nums.size()));
            }
            props = QStringLiteral("<w:pStyle w:val=\"ListParagraph\"/><w:numPr><w:ilvl w:val=\"%1\"/>"
                                   "<w:numId w:val=\"%2\"/></w:numPr>")
                        .arg(qMin(para.level, 8))
                        .arg(numbering.value(para.list));
            break;
        }
        case Para::Code:
            props = QStringLiteral("<w:pStyle w:val=\"Code\"/>");
            break;
        case Para::Quote:
            props = QStringLiteral("<w:pStyle w:val=\"Quote\"/>");
            break;
        case Para::Rule:
            props = QStringLiteral("<w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"BFBFBF\"/></w:pBdr>");
            break;
        case Para::Normal:
            break;
        }
        if (header)
            props += QStringLiteral("<w:keepNext/>");
        body += QStringLiteral("<w:p>");
        if (!props.isEmpty())
            body += QStringLiteral("<w:pPr>%1</w:pPr>").arg(props);
        if (para.check)
            run(Run{para.check == 2 ? QStringLiteral("☑ ") : QStringLiteral("☐ ")}, false);
        for (Run r : para.runs) {
            if (header)
                r.bold = true;
            run(r, para.kind == Para::Code);
        }
        body += QStringLiteral("</w:p>");
    }

    void table(const Table& grid) {
        int columns = 0;
        for (const auto& row : grid.rows)
            columns = qMax(columns, int(row.size()));
        if (columns == 0)
            return;
        const int width = 9026 / columns;   // el ancho útil de un A4 con márgenes de 2,54 cm, en vigésimos de punto
        body += QStringLiteral(
            "<w:tbl><w:tblPr><w:tblStyle w:val=\"TableGrid\"/><w:tblW w:w=\"5000\" w:type=\"pct\"/>"
            "<w:tblBorders>"
            "<w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"BFBFBF\"/>"
            "<w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"BFBFBF\"/>"
            "<w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"BFBFBF\"/>"
            "<w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"BFBFBF\"/>"
            "<w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"BFBFBF\"/>"
            "<w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"BFBFBF\"/>"
            "</w:tblBorders>"
            "<w:tblCellMar><w:top w:w=\"60\" w:type=\"dxa\"/><w:left w:w=\"100\" w:type=\"dxa\"/>"
            "<w:bottom w:w=\"60\" w:type=\"dxa\"/><w:right w:w=\"100\" w:type=\"dxa\"/></w:tblCellMar>"
            "<w:tblLook w:val=\"04A0\" w:firstRow=\"1\" w:lastRow=\"0\" w:firstColumn=\"0\" w:lastColumn=\"0\" "
            "w:noHBand=\"0\" w:noVBand=\"1\"/></w:tblPr><w:tblGrid>");
        for (int c = 0; c < columns; ++c)
            body += QStringLiteral("<w:gridCol w:w=\"%1\"/>").arg(width);
        body += QStringLiteral("</w:tblGrid>");
        for (qsizetype r = 0; r < grid.rows.size(); ++r) {
            const bool header = r == 0 && grid.rows.size() > 1;
            body += header ? QStringLiteral("<w:tr><w:trPr><w:tblHeader/></w:trPr>") : QStringLiteral("<w:tr>");
            for (int c = 0; c < columns; ++c) {
                body += QStringLiteral("<w:tc><w:tcPr><w:tcW w:w=\"%1\" w:type=\"dxa\"/>%2</w:tcPr>")
                            .arg(width)
                            .arg(header ? QStringLiteral("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"F2F2F2\"/>")
                                        : QString());
                const QList<Para> cell = c < grid.rows.at(r).size() ? grid.rows.at(r).at(c) : QList<Para>();
                // Una celda de Word tiene que llevar al menos un párrafo.
                if (cell.isEmpty())
                    body += QStringLiteral("<w:p/>");
                for (const Para& para : cell)
                    paragraph(para, header);
                body += QStringLiteral("</w:tc>");
            }
            body += QStringLiteral("</w:tr>");
        }
        // Detrás de una tabla, un párrafo: Word junta dos tablas seguidas.
        body += QStringLiteral("</w:tbl><w:p/>");
    }
};

QByteArray docxStyles() {
    return QByteArrayLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:docDefaults><w:rPrDefault><w:rPr>"
        "<w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\" w:eastAsia=\"Calibri\" w:cs=\"Calibri\"/>"
        "<w:sz w:val=\"22\"/><w:szCs w:val=\"22\"/><w:lang w:val=\"es-ES\"/></w:rPr></w:rPrDefault>"
        "<w:pPrDefault><w:pPr><w:spacing w:after=\"120\" w:line=\"276\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault>"
        "</w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading1\"><w:name w:val=\"heading 1\"/><w:basedOn w:val=\"Normal\"/>"
        "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before=\"360\" w:after=\"120\"/>"
        "<w:outlineLvl w:val=\"0\"/></w:pPr><w:rPr><w:b/><w:color w:val=\"1F2328\"/><w:sz w:val=\"36\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading2\"><w:name w:val=\"heading 2\"/><w:basedOn w:val=\"Normal\"/>"
        "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before=\"280\" w:after=\"100\"/>"
        "<w:outlineLvl w:val=\"1\"/></w:pPr><w:rPr><w:b/><w:color w:val=\"1F2328\"/><w:sz w:val=\"30\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading3\"><w:name w:val=\"heading 3\"/><w:basedOn w:val=\"Normal\"/>"
        "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before=\"240\" w:after=\"80\"/>"
        "<w:outlineLvl w:val=\"2\"/></w:pPr><w:rPr><w:b/><w:color w:val=\"1F2328\"/><w:sz w:val=\"26\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading4\"><w:name w:val=\"heading 4\"/><w:basedOn w:val=\"Normal\"/>"
        "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before=\"200\" w:after=\"60\"/>"
        "<w:outlineLvl w:val=\"3\"/></w:pPr><w:rPr><w:b/><w:i/><w:color w:val=\"1F2328\"/><w:sz w:val=\"24\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading5\"><w:name w:val=\"heading 5\"/><w:basedOn w:val=\"Heading4\"/>"
        "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:outlineLvl w:val=\"4\"/></w:pPr><w:rPr><w:sz w:val=\"22\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Heading6\"><w:name w:val=\"heading 6\"/><w:basedOn w:val=\"Heading5\"/>"
        "<w:next w:val=\"Normal\"/><w:qFormat/><w:pPr><w:outlineLvl w:val=\"5\"/></w:pPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"ListParagraph\"><w:name w:val=\"List Paragraph\"/>"
        "<w:basedOn w:val=\"Normal\"/><w:qFormat/><w:pPr><w:spacing w:after=\"60\"/><w:contextualSpacing/></w:pPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Code\"><w:name w:val=\"Code\"/><w:basedOn w:val=\"Normal\"/>"
        "<w:qFormat/><w:pPr><w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"F3F3F3\"/><w:spacing w:after=\"0\" "
        "w:line=\"240\" w:lineRule=\"auto\"/><w:ind w:left=\"144\" w:right=\"144\"/></w:pPr>"
        "<w:rPr><w:rFonts w:ascii=\"Consolas\" w:hAnsi=\"Consolas\" w:cs=\"Consolas\"/><w:sz w:val=\"19\"/></w:rPr></w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"Quote\"><w:name w:val=\"Quote\"/><w:basedOn w:val=\"Normal\"/>"
        "<w:qFormat/><w:pPr><w:pBdr><w:left w:val=\"single\" w:sz=\"18\" w:space=\"8\" w:color=\"D0D0D0\"/></w:pBdr>"
        "<w:ind w:left=\"360\"/></w:pPr><w:rPr><w:i/><w:color w:val=\"555555\"/></w:rPr></w:style>"
        "<w:style w:type=\"character\" w:styleId=\"CodeChar\"><w:name w:val=\"Code Char\"/>"
        "<w:rPr><w:rFonts w:ascii=\"Consolas\" w:hAnsi=\"Consolas\" w:cs=\"Consolas\"/><w:sz w:val=\"20\"/>"
        "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"F0F0F0\"/></w:rPr></w:style>"
        "<w:style w:type=\"character\" w:styleId=\"Hyperlink\"><w:name w:val=\"Hyperlink\"/>"
        "<w:rPr><w:color w:val=\"1F5FBF\"/><w:u w:val=\"single\"/></w:rPr></w:style>"
        "<w:style w:type=\"table\" w:default=\"1\" w:styleId=\"TableNormal\"><w:name w:val=\"Normal Table\"/>"
        "<w:tblPr><w:tblInd w:w=\"0\" w:type=\"dxa\"/><w:tblCellMar><w:top w:w=\"0\" w:type=\"dxa\"/>"
        "<w:left w:w=\"108\" w:type=\"dxa\"/><w:bottom w:w=\"0\" w:type=\"dxa\"/><w:right w:w=\"108\" w:type=\"dxa\"/>"
        "</w:tblCellMar></w:tblPr></w:style>"
        "<w:style w:type=\"table\" w:styleId=\"TableGrid\"><w:name w:val=\"Table Grid\"/><w:basedOn w:val=\"TableNormal\"/>"
        "<w:pPr><w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr></w:style>"
        "</w:styles>");
}

QByteArray docxNumbering(const QList<QPair<bool, int>>& nums) {
    static const QString bullets[] = {QStringLiteral("•"), QStringLiteral("◦"), QStringLiteral("▪")};
    static const char* const ordered[] = {"decimal", "lowerLetter", "lowerRoman"};
    QString out = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<w:numbering xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">");
    for (int kind = 0; kind < 2; ++kind) {
        out += QStringLiteral("<w:abstractNum w:abstractNumId=\"%1\"><w:multiLevelType w:val=\"hybridMultilevel\"/>").arg(kind);
        for (int level = 0; level < 9; ++level) {
            const int left = 720 + level * 360;
            if (kind == 0)
                out += QStringLiteral("<w:lvl w:ilvl=\"%1\"><w:start w:val=\"1\"/><w:numFmt w:val=\"bullet\"/>"
                                      "<w:lvlText w:val=\"%2\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%3\" "
                                      "w:hanging=\"360\"/></w:pPr></w:lvl>")
                           .arg(level)
                           .arg(bullets[level % 3])
                           .arg(left);
            else
                out += QStringLiteral("<w:lvl w:ilvl=\"%1\"><w:start w:val=\"1\"/><w:numFmt w:val=\"%2\"/>"
                                      "<w:lvlText w:val=\"%%3.\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%4\" "
                                      "w:hanging=\"360\"/></w:pPr></w:lvl>")
                           .arg(level)
                           .arg(QLatin1String(ordered[level % 3]))
                           .arg(level + 1)
                           .arg(left);
        }
        out += QStringLiteral("</w:abstractNum>");
    }
    // Cada lista, su número: así cada lista numerada empieza en su principio.
    for (qsizetype i = 0; i < nums.size(); ++i) {
        out += QStringLiteral("<w:num w:numId=\"%1\"><w:abstractNumId w:val=\"%2\"/>").arg(i + 1).arg(nums.at(i).first ? 1 : 0);
        if (nums.at(i).first)
            for (int level = 0; level < 9; ++level)
                out += QStringLiteral("<w:lvlOverride w:ilvl=\"%1\"><w:startOverride w:val=\"%2\"/></w:lvlOverride>")
                           .arg(level)
                           .arg(level == 0 ? nums.at(i).second : 1);
        out += QStringLiteral("</w:num>");
    }
    out += QStringLiteral("</w:numbering>");
    return out.toUtf8();
}

// Un zip sin comprimir: es lo que es un .docx, y Word lo abre igual.
class ZipWriter {
public:
    void add(const QString& name, const QByteArray& data) {
        const QByteArray file = name.toUtf8();
        const quint32 crc = crc32(data);
        const quint32 offset = quint32(m_out.size());
        QByteArray local;
        put32(local, 0x04034b50);
        put16(local, 20);           // versión necesaria
        put16(local, 0x0800);       // nombres en UTF-8
        put16(local, 0);            // sin comprimir
        put16(local, m_time);
        put16(local, m_date);
        put32(local, crc);
        put32(local, quint32(data.size()));
        put32(local, quint32(data.size()));
        put16(local, quint16(file.size()));
        put16(local, 0);
        m_out += local + file + data;

        put32(m_central, 0x02014b50);
        put16(m_central, 20);
        put16(m_central, 20);
        put16(m_central, 0x0800);
        put16(m_central, 0);
        put16(m_central, m_time);
        put16(m_central, m_date);
        put32(m_central, crc);
        put32(m_central, quint32(data.size()));
        put32(m_central, quint32(data.size()));
        put16(m_central, quint16(file.size()));
        put16(m_central, 0);
        put16(m_central, 0);
        put16(m_central, 0);
        put16(m_central, 0);
        put32(m_central, 0);
        put32(m_central, offset);
        m_central += file;
        ++m_entries;
    }

    QByteArray finish() {
        QByteArray out = m_out;
        const quint32 start = quint32(out.size());
        out += m_central;
        put32(out, 0x06054b50);
        put16(out, 0);
        put16(out, 0);
        put16(out, m_entries);
        put16(out, m_entries);
        put32(out, quint32(m_central.size()));
        put32(out, start);
        put16(out, 0);
        return out;
    }

private:
    static void put16(QByteArray& out, quint16 v) {
        out.append(char(v & 0xff));
        out.append(char(v >> 8));
    }
    static void put32(QByteArray& out, quint32 v) {
        put16(out, quint16(v & 0xffff));
        put16(out, quint16(v >> 16));
    }
    static quint32 crc32(const QByteArray& data) {
        static quint32 table[256] = {};
        if (table[1] == 0)
            for (quint32 i = 0; i < 256; ++i) {
                quint32 c = i;
                for (int k = 0; k < 8; ++k)
                    c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
                table[i] = c;
            }
        quint32 crc = 0xffffffffu;
        for (const char byte : data)
            crc = table[(crc ^ quint8(byte)) & 0xff] ^ (crc >> 8);
        return crc ^ 0xffffffffu;
    }

    QByteArray m_out, m_central;
    quint16 m_entries = 0;
    const QDateTime m_now = QDateTime::currentDateTime();
    const quint16 m_time = quint16((m_now.time().hour() << 11) | (m_now.time().minute() << 5) | (m_now.time().second() / 2));
    const quint16 m_date = quint16(((qMax(1980, m_now.date().year()) - 1980) << 9) | (m_now.date().month() << 5) | m_now.date().day());
};

QByteArray toDocx(const QList<Item>& items, const QString& title) {
    DocxBody doc;
    for (const Item& item : items) {
        if (item.table)
            doc.table(item.grid);
        else
            doc.paragraph(item.para);
    }
    const QString document = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><w:body>%1"
        "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" "
        "w:left=\"1440\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/></w:sectPr></w:body></w:document>")
                                 .arg(doc.body);
    QString relations = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" "
        "Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering\" "
        "Target=\"numbering.xml\"/>");
    for (qsizetype i = 0; i < doc.links.size(); ++i)
        relations += QStringLiteral("<Relationship Id=\"rId%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/"
                                    "2006/relationships/hyperlink\" Target=\"%2\" TargetMode=\"External\"/>")
                         .arg(100 + i)
                         .arg(xml(doc.links.at(i)));
    relations += QStringLiteral("</Relationships>");
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    const QString core = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" "
        "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"><dc:title>%1</dc:title><dc:creator>Hex-core</dc:creator>"
        "<dcterms:created xsi:type=\"dcterms:W3CDTF\">%2</dcterms:created>"
        "<dcterms:modified xsi:type=\"dcterms:W3CDTF\">%2</dcterms:modified></cp:coreProperties>")
                             .arg(xml(title), now);

    ZipWriter zip;
    zip.add(QStringLiteral("[Content_Types].xml"), QByteArrayLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/word/document.xml\" "
        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" "
        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/numbering.xml\" "
        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>"
        "<Override PartName=\"/docProps/core.xml\" "
        "ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
        "</Types>"));
    zip.add(QStringLiteral("_rels/.rels"), QByteArrayLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
        "officeDocument\" Target=\"word/document.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/"
        "core-properties\" Target=\"docProps/core.xml\"/>"
        "</Relationships>"));
    zip.add(QStringLiteral("docProps/core.xml"), core.toUtf8());
    zip.add(QStringLiteral("word/document.xml"), document.toUtf8());
    zip.add(QStringLiteral("word/styles.xml"), docxStyles());
    zip.add(QStringLiteral("word/numbering.xml"), docxNumbering(doc.nums));
    zip.add(QStringLiteral("word/_rels/document.xml.rels"), relations.toUtf8());
    return zip.finish();
}

// ---- PDF ----

QString writePdf(const QString& title, const QString& markdown, const QString& path) {
    QTextDocument document;
    document.setDefaultFont(documentFont(10.5));
    document.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub | QTextDocument::MarkdownNoHTML));
    // Lo que el Markdown no decide: la letra del código, el fondo de sus bloques,
    // el aire de los títulos, el color de los enlaces y las rayas de las tablas.
    struct Span {
        int start, end;
        bool link;
    };
    QList<Span> spans;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        QTextBlockFormat format = block.blockFormat();
        QTextCursor whole(block);
        whole.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        if (format.headingLevel() > 0) {
            format.setTopMargin(format.headingLevel() <= 2 ? 14 : 10);
            format.setBottomMargin(4);
            whole.setBlockFormat(format);
        } else if (isCodeBlock(format)) {
            format.setBackground(QColor(0xf3, 0xf3, 0xf3));
            format.setLeftMargin(6);
            format.setRightMargin(6);
            // Aire por fuera del bloque, no entre sus líneas.
            const bool startsCode = !block.previous().isValid() || !isCodeBlock(block.previous().blockFormat());
            const bool endsCode = !block.next().isValid() || !isCodeBlock(block.next().blockFormat());
            format.setTopMargin(startsCode ? 8 : 0);
            format.setBottomMargin(endsCode ? 8 : 0);
            whole.setBlockFormat(format);
            QTextCharFormat mono;
            mono.setFontFamilies(monospaceFamilies());
            mono.setFontPointSize(9);
            whole.mergeCharFormat(mono);
        } else if (format.intProperty(QTextFormat::BlockQuoteLevel) > 0) {
            format.setLeftMargin(18 * format.intProperty(QTextFormat::BlockQuoteLevel));
            format.setTopMargin(6);
            format.setBottomMargin(6);
            whole.setBlockFormat(format);
            QTextCharFormat quote;
            quote.setForeground(QColor(0x55, 0x55, 0x55));
            quote.setFontItalic(true);
            whole.mergeCharFormat(quote);
        } else if (!block.textList()) {
            format.setBottomMargin(qMax(format.bottomMargin(), 6.0));
            whole.setBlockFormat(format);
        }
        // Se apuntan y se cambian después: cambiar el formato parte los trozos
        // que se están recorriendo.
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            const QTextCharFormat chars = fragment.charFormat();
            if (chars.isAnchor())
                spans.append({fragment.position(), fragment.position() + fragment.length(), true});
            else if (chars.fontFixedPitch() && !isCodeBlock(format))
                spans.append({fragment.position(), fragment.position() + fragment.length(), false});
        }
    }
    for (const Span& span : std::as_const(spans)) {
        QTextCursor piece(&document);
        piece.setPosition(span.start);
        piece.setPosition(span.end, QTextCursor::KeepAnchor);
        QTextCharFormat change;
        if (span.link) {
            change.setForeground(QColor(0x1f, 0x5f, 0xbf));
            change.setFontUnderline(true);
        } else {
            change.setFontFamilies(monospaceFamilies());
            change.setFontPointSize(9.5);
            change.setBackground(QColor(0xf0, 0xf0, 0xf0));
        }
        piece.mergeCharFormat(change);
    }
    for (QTextFrame* frame : document.rootFrame()->childFrames()) {
        auto* table = qobject_cast<QTextTable*>(frame);
        if (!table)
            continue;
        QTextTableFormat format = table->format();
        format.setBorder(0.6);
        format.setBorderBrush(QColor(0xbf, 0xbf, 0xbf));
        format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        format.setBorderCollapse(true);
        format.setCellPadding(4);
        format.setCellSpacing(0);
        format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        format.setHeaderRowCount(table->rows() > 1 ? 1 : 0);
        format.setTopMargin(8);
        format.setBottomMargin(10);
        table->setFormat(format);
        // Cada celda con su raya: las que trae el Markdown no llevan.
        for (int r = 0; r < table->rows(); ++r)
            for (int c = 0; c < table->columns(); ++c) {
                QTextTableCell cell = table->cellAt(r, c);
                QTextTableCellFormat lines = cell.format().toTableCellFormat();
                lines.setBorder(0.6);
                lines.setBorderBrush(QColor(0xbf, 0xbf, 0xbf));
                lines.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                lines.setPadding(4);
                cell.setFormat(lines);
            }
        if (table->rows() > 1)
            for (int c = 0; c < table->columns(); ++c) {
                QTextTableCell cell = table->cellAt(0, c);
                QTextCharFormat shade = cell.format();
                shade.setBackground(QColor(0xf2, 0xf2, 0xf2));
                shade.setFontWeight(QFont::Bold);
                cell.setFormat(shade);
            }
    }
    QPdfWriter writer(path);
    writer.setTitle(title);
    writer.setCreator(QStringLiteral("Hex-core"));
    writer.setPageSize(QPageSize(QPageSize::A4));
    // El documento pone sus 2 cm de margen al imprimirse; aquí, solo un poco más.
    writer.setPageMargins(QMarginsF(5, 5, 5, 5), QPageLayout::Millimeter);
    document.print(&writer);
    return {};
}

}

QStringList documentFormats() {
    return {QStringLiteral("pdf"), QStringLiteral("docx"), QStringLiteral("txt"), QStringLiteral("md")};
}

QString normalizedDocumentFormat(const QString& format) {
    QString f = format.trimmed().toLower();
    if (f.startsWith(QLatin1Char('.')))
        f.remove(0, 1);
    if (f == QLatin1String("pdf"))
        return QStringLiteral("pdf");
    if (f == QLatin1String("docx") || f == QLatin1String("doc") || f == QLatin1String("word"))
        return QStringLiteral("docx");
    if (f == QLatin1String("txt") || f == QLatin1String("text") || f == QLatin1String("texto") ||
        f == QLatin1String("plain") || f == QLatin1String("plaintext"))
        return QStringLiteral("txt");
    if (f == QLatin1String("md") || f == QLatin1String("markdown"))
        return QStringLiteral("md");
    return {};
}

QString documentFileName(const QString& name, const QString& format) {
    QString base = name.trimmed();
    // Si el modelo ya le puso la extensión, fuera: se pone la del formato.
    static const QRegularExpression extension(QStringLiteral("\\.(pdf|docx?|txt|md|markdown)$"),
                                              QRegularExpression::CaseInsensitiveOption);
    base.remove(extension);
    static const QRegularExpression forbidden(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    base.replace(forbidden, QStringLiteral(" "));
    base = base.simplified();
    while (base.endsWith(QLatin1Char('.')) || base.endsWith(QLatin1Char(' ')))
        base.chop(1);
    if (base.size() > 80)
        base = base.left(80).trimmed();
    if (base.isEmpty())
        base = QStringLiteral("document");
    return base + QLatin1Char('.') + format;
}

QString describeDocument(const QString& markdown) {
    static const QRegularExpression heading(QStringLiteral("^\\s{0,3}(#{1,6})\\s+(.+?)\\s*#*\\s*$"));
    static const QRegularExpression separator(QStringLiteral("^\\s*\\|?\\s*:?-{2,}:?\\s*(\\|\\s*:?-{2,}:?\\s*)*\\|?\\s*$"));
    static const QRegularExpression item(QStringLiteral("^\\s*([-*+]|\\d+[.)])\\s+\\S"));
    static const QRegularExpression fence(QStringLiteral("^\\s*(```|~~~)"));
    QStringList headings;
    int tables = 0, items = 0, codeBlocks = 0;
    bool inCode = false;
    QString prose;
    for (const QString& line : markdown.split(QLatin1Char('\n'))) {
        if (fence.match(line).hasMatch()) {
            if (!inCode)
                ++codeBlocks;
            inCode = !inCode;
            continue;
        }
        if (inCode)
            continue;
        if (const QRegularExpressionMatch m = heading.match(line); m.hasMatch()) {
            if (m.captured(1).size() <= 3 && headings.size() < 12)
                headings.append(m.captured(2).trimmed());
        } else if (separator.match(line).hasMatch() && line.contains(QLatin1Char('-'))) {
            ++tables;
        } else if (item.match(line).hasMatch()) {
            ++items;
        }
        prose += line + QLatin1Char(' ');
    }
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}]+"));
    int words = 0;
    for (auto it = word.globalMatch(prose); it.hasNext(); it.next())
        ++words;
    QStringList parts;
    parts.append(QStringLiteral("about %1 words").arg(words));
    if (!headings.isEmpty())
        parts.append(QStringLiteral("headings: %1").arg(headings.join(QStringLiteral(" / "))));
    if (tables > 0)
        parts.append(QStringLiteral("%1 table%2").arg(tables).arg(tables == 1 ? "" : "s"));
    if (items > 0)
        parts.append(QStringLiteral("%1 list item%2").arg(items).arg(items == 1 ? "" : "s"));
    if (codeBlocks > 0)
        parts.append(QStringLiteral("%1 code block%2").arg(codeBlocks).arg(codeBlocks == 1 ? "" : "s"));
    return parts.join(QStringLiteral("; "));
}

QString writeDocument(const QString& format, const QString& title, const QString& markdown, const QString& path) {
    const QString kind = normalizedDocumentFormat(format);
    if (kind.isEmpty())
        return QStringLiteral("unknown format: %1").arg(format);
    if (kind == QLatin1String("pdf")) {
        // QPdfWriter no dice si pudo escribir: se mira antes que se puede.
        QFile probe(path);
        if (!probe.open(QIODevice::WriteOnly))
            return probe.errorString();
        probe.close();
        writePdf(title, markdown, path);
        if (QFileInfo(path).size() == 0)
            return QStringLiteral("the PDF could not be written");
        return {};
    }
    QByteArray bytes;
    if (kind == QLatin1String("docx"))
        bytes = toDocx(readDocument(markdown), title);
    else if (kind == QLatin1String("txt"))
        bytes = toPlainText(readDocument(markdown)).toUtf8();
    else
        bytes = (markdown.endsWith(QLatin1Char('\n')) ? markdown : markdown + QLatin1Char('\n')).toUtf8();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    file.write(bytes);
    if (!file.commit())
        return file.errorString();
    return {};
}

}
