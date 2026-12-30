#include "document_content.hpp"
#include "zip_writer.hpp"

#include <QBuffer>
#include <QDateTime>
#include <QHash>

namespace hexcore::detail {

namespace {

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

// El ancho de cada columna según lo que lleva, en vigésimos de punto: entre todas,
// el ancho útil de un A4 con márgenes de 2,54 cm. A cada una le toca lo que ocupa
// su línea más larga y, si no caben, al menos su palabra más larga.
QList<int> columnWidths(const Table& grid, int columns) {
    constexpr int kPage = 9026, kPadding = 200, kLetter = 115;   // una letra de Calibri 11, por lo alto
    QList<int> least(columns, kPadding + 3 * kLetter), wanted = least;
    for (const auto& row : grid.rows)
        for (qsizetype c = 0; c < row.size(); ++c)
            for (const Para& para : row.at(c))
                for (const QString& line : para.plain().split(QChar::LineSeparator)) {
                    wanted[c] = qMax(wanted[c], kPadding + int(qMin<qsizetype>(line.size(), 200)) * kLetter);
                    for (const QString& word : line.split(QLatin1Char(' ')))
                        least[c] = qMax(least[c], kPadding + int(qMin<qsizetype>(word.size(), 24)) * kLetter);
                }
    qint64 leastSum = 0, wantedSum = 0;
    for (int c = 0; c < columns; ++c) {
        leastSum += least[c];
        wantedSum += wanted[c];
    }
    QList<int> widths;
    int used = 0;
    for (int c = 0; c < columns; ++c) {
        qint64 width = 0;
        if (wantedSum <= kPage)
            width = wanted[c] * qint64(kPage) / wantedSum;
        else if (leastSum < kPage)
            width = least[c] + (wanted[c] - least[c]) * (kPage - leastSum) / (wantedSum - leastSum);
        else
            width = least[c] * qint64(kPage) / leastSum;
        widths.append(int(width));
        used += int(width);
    }
    widths.last() += kPage - used;   // lo que se quedó al redondear
    return widths;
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
        if (para.align & (Qt::AlignRight | Qt::AlignHCenter))
            props += QStringLiteral("<w:jc w:val=\"%1\"/>")
                         .arg(para.align & Qt::AlignRight ? QStringLiteral("right") : QStringLiteral("center"));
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
        const QList<int> widths = columnWidths(grid, columns);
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
            body += QStringLiteral("<w:gridCol w:w=\"%1\"/>").arg(widths.at(c));
        body += QStringLiteral("</w:tblGrid>");
        for (qsizetype r = 0; r < grid.rows.size(); ++r) {
            const bool header = r == 0 && grid.rows.size() > 1;
            body += header ? QStringLiteral("<w:tr><w:trPr><w:tblHeader/></w:trPr>") : QStringLiteral("<w:tr>");
            for (int c = 0; c < columns; ++c) {
                body += QStringLiteral("<w:tc><w:tcPr><w:tcW w:w=\"%1\" w:type=\"dxa\"/>%2</w:tcPr>")
                            .arg(widths.at(c))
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
                // Su «%1.» va aparte: seguido, `arg` lo tomaba por un hueco suyo y
                // Word numeraba «720.» toda la lista.
                out += QStringLiteral("<w:lvl w:ilvl=\"%1\"><w:start w:val=\"1\"/><w:numFmt w:val=\"%2\"/>")
                           .arg(QString::number(level), QLatin1String(ordered[level % 3])) +
                       QStringLiteral("<w:lvlText w:val=\"%") + QString::number(level + 1) +
                       QStringLiteral(".\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%1\" w:hanging=\"360\"/>"
                                      "</w:pPr></w:lvl>").arg(left);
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

}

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

    // Un .docx es un ZIP; sin comprimir, Word lo abre igual.
    QByteArray bytes;
    QBuffer out(&bytes);
    out.open(QIODevice::WriteOnly);
    ZipWriter zip(&out, false);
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
    zip.finish();
    return bytes;
}

}
