#include "document_content.hpp"

#include <QHash>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>

namespace hexcore::detail {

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

namespace {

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
    para.align = format.alignment() & Qt::AlignHorizontal_Mask;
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

}

QList<Item> readDocument(const QString& markdown) {
    QTextDocument document;
    loadMarkdown(&document, markdown);
    QList<Item> items;
    QHash<const QTextList*, int> lists;
    readFrame(document.rootFrame(), items, lists);
    return items;
}

}
