#include "document_content.hpp"

#include <QColor>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>

namespace hexcore::detail {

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
