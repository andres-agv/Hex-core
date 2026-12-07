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
    document.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub |
                                                                   QTextDocument::MarkdownNoHTML));
    QList<Item> items;
    QHash<const QTextList*, int> lists;
    readFrame(document.rootFrame(), items, lists);
    return items;
}

// ---- Texto plano ----

namespace {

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

}
