#include "markdown.hpp"

#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>

namespace hexui {

namespace {
// En píxeles de pantalla.
constexpr int kParagraphGap = 12;   // entre párrafos
constexpr int kItemGap = 5;         // entre elementos de una lista
constexpr int kListStep = 26;       // lo que se mete cada nivel de lista
constexpr int kLineHeight = 135;    // interlineado, en tanto por ciento

bool isCode(const QTextBlockFormat& format) {
    return format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage)
           || format.nonBreakableLines();
}
}

QString Markdown::toHtml(const QString& markdown) {
    QTextDocument document;
    document.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub | QTextDocument::MarkdownNoHTML));

    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        QTextBlockFormat format = block.blockFormat();
        QTextList* list = block.textList();
        const bool last = !block.next().isValid();
        if (isCode(format)) {
            // El código va seguido; solo se separa de lo que venga después.
            const bool ends = last || !isCode(block.next().blockFormat());
            format.setTopMargin(0);
            format.setBottomMargin(ends && !last ? kParagraphGap : 0);
        } else {
            format.setLineHeight(kLineHeight, QTextBlockFormat::ProportionalHeight);
            format.setTopMargin(0);
            if (list) {
                // El último elemento cierra la lista como cierra un párrafo.
                const bool closes = !block.next().isValid() || !block.next().textList();
                format.setBottomMargin(last ? 0 : closes ? kParagraphGap : kItemGap);
                // La sangría la pone el margen, no la lista: la de la lista es
                // fija y demasiado ancha.
                format.setLeftMargin(kListStep * list->format().indent());
            } else {
                format.setBottomMargin(last ? 0 : kParagraphGap);
            }
        }
        QTextCursor cursor(block);
        cursor.setBlockFormat(format);

        // El código, en una letra de ancho fijo que se lea bien: la primera que
        // haya en el sistema.
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!isCode(format) && !fragment.charFormat().fontFixedPitch())
                continue;
            QTextCharFormat mono;
            mono.setFontFamilies({QStringLiteral("Consolas"), QStringLiteral("Cascadia Mono"),
                                  QStringLiteral("DejaVu Sans Mono"), QStringLiteral("monospace")});
            QTextCursor piece(&document);
            piece.setPosition(fragment.position());
            piece.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
            piece.mergeCharFormat(mono);
        }
    }

    // Las listas, sin sangría propia y con el mismo punto se escriban con «-»,
    // «*» o «+». Cada una se toca una sola vez.
    QList<QTextList*> lists;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
        if (QTextList* list = block.textList(); list && !lists.contains(list))
            lists.append(list);
    for (QTextList* list : lists) {
        QTextListFormat format = list->format();
        switch (format.style()) {
        case QTextListFormat::ListCircle:
        case QTextListFormat::ListSquare:
            format.setStyle(QTextListFormat::ListDisc);
            break;
        default:
            break;
        }
        format.setIndent(0);
        list->setFormat(format);
    }

    // Solo el cuerpo: la cabecera fija una letra y un tamaño que no son los de
    // la pantalla.
    QString html = document.toHtml();
    const qsizetype body = html.indexOf(QLatin1String("<body"));
    const qsizetype start = body < 0 ? -1 : html.indexOf(QLatin1Char('>'), body);
    const qsizetype end = html.lastIndexOf(QLatin1String("</body>"));
    if (start >= 0 && end > start)
        html = html.mid(start + 1, end - start - 1);
    return html.trimmed();
}

}
