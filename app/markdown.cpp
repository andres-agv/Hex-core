#include "markdown.hpp"

#include <QCache>
#include <QClipboard>
#include <QColor>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>

#include <functional>

namespace hexui {

namespace {
// En píxeles de pantalla.
constexpr int kParagraphGap = 12;   // entre párrafos
constexpr int kItemGap = 5;         // entre elementos de una lista
constexpr int kListStep = 26;       // lo que se mete cada nivel de lista
constexpr int kCellPadding = 7;     // el aire dentro de una celda de tabla
// El aire entre una línea y la siguiente. En píxeles enteros y no en tanto por
// ciento: con un 135 % cada línea caía en una fracción de píxel distinta y el
// texto se pintaba entre dos filas (rayas finas bajo las líneas).
constexpr int kLineGap = 8;
// Cuántas letras del final se desvanecen mientras sale la respuesta.
constexpr int kFadeLetters = 28;

bool isCode(const QTextBlockFormat& format) {
    return format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage)
           || format.nonBreakableLines();
}
}

namespace {
// Las rutas de Windows, con sus barras: en Markdown una barra invertida delante
// de un signo lo «escapa» y desaparece, y `C:\Users\ana\.cache` o
// `…\wsl\{656a…}` salían sin ella. Dentro de una ruta (desde `X:\` hasta el fin
// de la línea, de la celda o del código en línea) esas barras se doblan, que es
// como se escribe una de verdad. Dentro de código en línea ya son literales.
QString keepPathSlashes(const QString& markdown) {
    QString out;
    out.reserve(markdown.size() + 16);
    bool code = false;   // entre comillas invertidas
    bool path = false;
    for (qsizetype i = 0; i < markdown.size(); ++i) {
        const QChar c = markdown.at(i);
        if (c == QLatin1Char('`'))
            code = !code;
        if (c == QLatin1Char('\n') || c == QLatin1Char('|') || c == QLatin1Char('`'))
            path = false;
        else if (!path && c.isLetter() && markdown.mid(i + 1, 2) == QLatin1String(":\\") &&
                 (i == 0 || !markdown.at(i - 1).isLetterOrNumber()))
            path = true;
        out += c;
        if (c == QLatin1Char('\\') && path && !code && i + 1 < markdown.size() && (markdown.at(i + 1).isPunct() || markdown.at(i + 1).isSymbol()) &&
            markdown.at(i + 1) != QLatin1Char('\\'))
            out += c;
    }
    return out;
}
}

// Las direcciones sueltas, como enlace (`<…>`): el lector solo reconoce las
// de siempre, no las de este equipo o la red de casa ni las que llevan puerto
// (`http://127.0.0.1:8384/`, la de un servidor que se acaba de arrancar). Se
// dejan las del código y las que ya son parte de un enlace.
static QString linkBareAddresses(const QString& markdown) {
    static const QRegularExpression address(QStringLiteral(R"(https?://[^\s<>()\[\]`"']+)"));
    QStringList lines = markdown.split(QLatin1Char('\n'));
    bool fenced = false;
    for (QString& line : lines) {
        if (line.trimmed().startsWith(QLatin1String("```")) || line.trimmed().startsWith(QLatin1String("~~~"))) {
            fenced = !fenced;
            continue;
        }
        if (fenced || line.startsWith(QLatin1String("    ")) || !line.contains(QLatin1String("://")))
            continue;
        QString out;
        qsizetype from = 0;
        auto found = address.globalMatch(line);
        while (found.hasNext()) {
            const QRegularExpressionMatch match = found.next();
            qsizetype start = match.capturedStart();
            QString url = match.captured();
            // Lo que cierra la frase no es de la dirección.
            while (!url.isEmpty() && QStringLiteral(".,;:!?*_~").contains(url.back()))
                url.chop(1);
            const QChar before = start > 0 ? line.at(start - 1) : QChar();
            const bool inCode = line.left(start).count(QLatin1Char('`')) % 2 == 1;
            if (url.isEmpty() || inCode || before == QLatin1Char('(') || before == QLatin1Char('<') ||
                before == QLatin1Char('[') || before == QLatin1Char('"'))
                continue;
            out += line.mid(from, start - from) + QLatin1Char('<') + url + QLatin1Char('>');
            from = start + url.size();
        }
        if (from > 0)
            line = out + line.mid(from);
    }
    return lines.join(QLatin1Char('\n'));
}

QString Markdown::toHtml(const QString& text, bool light, const QString& link, const QString& fade) {
    const QString markdown = keepPathSlashes(linkBareAddresses(text));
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
        } else if (QTextCursor(block).currentTable()) {
            // En una celda no hay párrafos que separar: el aire lo pone la tabla.
            format.setTopMargin(0);
            format.setBottomMargin(0);
        } else {
            format.setLineHeight(kLineGap, QTextBlockFormat::LineDistanceHeight);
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
            // Los enlaces, en el color del acento: el azul por defecto no se lee
            // sobre el fondo oscuro.
            if (fragment.charFormat().isAnchor()) {
                QTextCharFormat anchor;
                anchor.setForeground(QColor(!link.isEmpty() ? link
                                            : light       ? QStringLiteral("#1f8f72")
                                                          : QStringLiteral("#7fd1b9")));
                anchor.setFontUnderline(true);
                QTextCursor piece(&document);
                piece.setPosition(fragment.position());
                piece.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
                piece.mergeCharFormat(anchor);
            }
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

    // Las tablas, limpias: sin rejilla ni marco, solo una raya fina bajo cada
    // fila (algo más marcada bajo la cabecera) y aire en las celdas. La
    // cabecera ya va en negrita. Qt Quick no pinta los bordes de cada celda
    // (solo la rejilla entera) ni su fondo, pero sí el de un párrafo: cada raya
    // es una fila de un píxel con un párrafo de fondo, entre las de verdad.
    const QColor rule(light ? QStringLiteral("#e1e3e7") : QStringLiteral("#2c2f35"));
    const QColor headRule(light ? QStringLiteral("#c4c8ce") : QStringLiteral("#43474f"));
    const QList<QTextFrame*> frames = document.rootFrame()->childFrames();
    for (QTextFrame* frame : frames) {
        auto* table = qobject_cast<QTextTable*>(frame);
        if (!table)
            continue;
        QTextTableFormat format = table->format();
        format.setCellPadding(0);
        format.setCellSpacing(0);
        format.setBorder(0);
        format.setBorderStyle(QTextFrameFormat::BorderStyle_None);
        format.setBorderCollapse(true);
        format.setTopMargin(0);
        format.setBottomMargin(kParagraphGap);
        table->setFormat(format);
        const int columns = table->columns();
        for (int row = 0; row < table->rows(); ++row)
            for (int column = 0; column < columns; ++column) {
                QTextTableCell cell = table->cellAt(row, column);
                QTextTableCellFormat look = cell.format().toTableCellFormat();
                look.setTopPadding(kCellPadding + 2);
                look.setBottomPadding(kCellPadding + 2);
                look.setLeftPadding(column == 0 ? 0 : kCellPadding * 2);
                look.setRightPadding(kCellPadding * 2);
                cell.setFormat(look);
            }
        // De abajo arriba, para que los índices no se muevan al meter filas.
        for (int row = table->rows() - 2; row >= 0; --row) {
            table->insertRows(row + 1, 1);
            for (int column = 0; column < columns; ++column) {
                QTextTableCell line = table->cellAt(row + 1, column);
                QTextTableCellFormat look = line.format().toTableCellFormat();
                look.setPadding(0);
                line.setFormat(look);
                QTextCursor inside = line.firstCursorPosition();
                QTextBlockFormat thin = inside.blockFormat();
                thin.setLineHeight(1, QTextBlockFormat::FixedHeight);
                thin.setTopMargin(0);
                thin.setBottomMargin(0);
                thin.setBackground(row == 0 ? headRule : rule);
                inside.setBlockFormat(thin);
                QTextCharFormat tiny;
                tiny.setFontPointSize(1);
                inside.setBlockCharFormat(tiny);
                // Vacía, al pasar a HTML se perdería con su color: un espacio
                // sin ancho (al copiar se quita).
                inside.insertText(QString(QChar(0x200b)), tiny);
            }
        }
    }
    // En una celda, una ruta larga no tiene espacios y se partía por cualquier
    // letra. Tras cada barra va un espacio sin ancho: ahí es donde puede
    // cortarse. (Al copiar se quita: ver AnswerText.qml.)
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        if (!QTextCursor(block).currentTable())
            continue;
        const QString inside = block.text();
        for (qsizetype i = inside.size() - 2; i >= 0; --i) {
            if (inside.at(i) != QLatin1Char('\\') && inside.at(i) != QLatin1Char('/'))
                continue;
            QTextCursor after(&document);
            after.setPosition(block.position() + int(i) + 1);
            after.insertText(QString(QChar(0x200b)));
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

    // Lo último que ha llegado, desvanecido: la última letra casi no se ve y
    // cada una se aclara según llegan otras detrás. Solo cambia el color, así
    // que nada se mueve de sitio.
    if (const QColor base(fade); !fade.isEmpty() && base.isValid()) {
        // La última posición es el fin del último párrafo, no una letra.
        const int last = document.characterCount() - 2;
        for (int i = 0; i < kFadeLetters && last - i >= 0; ++i) {
            QTextCursor letter(&document);
            letter.setPosition(last - i);
            // Dentro de una tabla no: una selección que pasa de una celda a
            // otra coge las celdas enteras, y la tabla salía toda gris.
            if (letter.currentTable())
                continue;
            letter.setPosition(last - i + 1, QTextCursor::KeepAnchor);
            if (letter.currentTable())
                continue;
            // El color que ya tuviera (un enlace) se respeta.
            const QBrush own = letter.charFormat().foreground();
            QColor color = own.style() == Qt::NoBrush ? base : own.color();
            color.setAlphaF(float(i + 1) / float(kFadeLetters + 1));
            QTextCharFormat faded;
            faded.setForeground(color);
            letter.mergeCharFormat(faded);
        }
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

QString Markdown::settled(const QString& markdown) {
    // Un punto de lista, un número (con su punto o no), almohadillas, una
    // cita, una regla o un subrayado a medias, o el principio de una valla.
    static const QRegularExpression marker(QStringLiteral(
        "^[ \\t]*(?:[-*+]|\\d{1,9}[.)]?|#{1,6}|>+|[-*_=][-*_= \\t]*|`{1,2}|~{1,2})?[ \\t]*$"));
    const qsizetype start = markdown.lastIndexOf(QLatin1Char('\n')) + 1;
    if (!marker.match(QStringView(markdown).mid(start)).hasMatch())
        return markdown;
    return markdown.left(start);
}

namespace {

int g_rendered = 0;

// Lo ya pintado de los trozos cerrados, por lo que ocupa (unos 8 MB de letras).
QString remembered(const QString& key, const std::function<QString()>& paint) {
    static QCache<QString, QString> cache(4 * 1024 * 1024);
    if (const QString* known = cache.object(key))
        return *known;
    ++g_rendered;
    const QString html = paint();
    cache.insert(key, new QString(html), qMax<qsizetype>(1, key.size() + html.size()));
    return html;
}

}

int Markdown::rendered() {
    return g_rendered;
}

QVariantList Markdown::pieces(const QString& markdown, bool light, const QString& link, const QString& fade) {
    static const QRegularExpression open(QStringLiteral("^([ \\t]*)(`{3,}|~{3,})[ \\t]*([^`\\s]*)"));
    QVariantList out;
    QStringList text;
    const QString look = (light ? QStringLiteral("L") : QStringLiteral("D")) + link + QLatin1Char('\n');
    auto flushText = [&](bool last = false) {
        const QString joined = text.join(QLatin1Char('\n'));
        text.clear();
        if (joined.trimmed().isEmpty())
            return;
        // El último, mientras sale desvanecido, cambia con cada letra: no se guarda.
        QString html;
        if (last && !fade.isEmpty()) {
            ++g_rendered;
            html = toHtml(joined, light, link, fade);
        } else {
            html = remembered(QLatin1Char('t') + look + joined, [&] { return toHtml(joined, light, link); });
        }
        out.append(QVariantMap{{QStringLiteral("code"), false}, {QStringLiteral("html"), html}});
    };
    const QStringList lines = markdown.split(QLatin1Char('\n'));
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QRegularExpressionMatch fence = open.match(lines[i]);
        if (!fence.hasMatch()) {
            text << lines[i];
            continue;
        }
        flushText();
        const qsizetype indent = fence.capturedLength(1);
        const QChar mark = fence.captured(2).at(0);
        const qsizetype length = fence.capturedLength(2);
        const QString language = fence.captured(3);
        QStringList code;
        qsizetype j = i + 1;
        for (; j < lines.size(); ++j) {
            const QString trimmed = lines[j].trimmed();
            if (trimmed.size() >= length && trimmed.count(mark) == trimmed.size())
                break;
            // Sin la sangría que traía la valla (un bloque dentro de una lista).
            QString line = lines[j];
            qsizetype cut = 0;
            while (cut < indent && cut < line.size() && (line[cut] == QLatin1Char(' ') || line[cut] == QLatin1Char('\t')))
                ++cut;
            code << line.mid(cut);
        }
        // Mientras sale, la última línea puede ser media valla de cierre.
        if (j == lines.size() && !code.isEmpty() && !code.last().trimmed().isEmpty()
            && code.last().trimmed().count(mark) == code.last().trimmed().size())
            code.removeLast();
        while (!code.isEmpty() && code.last().trimmed().isEmpty())
            code.removeLast();
        const QString source = code.join(QLatin1Char('\n'));
        // Lo que mide la línea más larga, en letras (un tabulador son cuatro).
        qsizetype columns = 0;
        for (const QString& line : code)
            columns = qMax(columns, line.size() + 3 * line.count(QLatin1Char('\t')));
        // Sin su valla de cierre aún está llegando y cambia con cada línea.
        QString html;
        if (j == lines.size()) {
            ++g_rendered;
            html = highlight(source, language, light);
        } else {
            html = remembered(QLatin1Char('c') + look + language + QLatin1Char('\n') + source,
                              [&] { return highlight(source, language, light); });
        }
        out.append(QVariantMap{{QStringLiteral("code"), true},
                               {QStringLiteral("text"), source},
                               {QStringLiteral("language"), language},
                               {QStringLiteral("columns"), columns},
                               {QStringLiteral("html"), html}});
        i = j;
    }
    flushText(true);
    return out;
}

QString Markdown::suffix(const QString& language) {
    static const QHash<QString, QString> suffixes = {
        {"python", "py"}, {"py", "py"}, {"python3", "py"}, {"c", "c"}, {"cpp", "cpp"}, {"c++", "cpp"},
        {"cc", "cpp"}, {"h", "h"}, {"hpp", "hpp"}, {"arduino", "ino"}, {"ino", "ino"}, {"cs", "cs"},
        {"csharp", "cs"}, {"c#", "cs"}, {"java", "java"}, {"kotlin", "kt"}, {"kt", "kt"}, {"swift", "swift"},
        {"js", "js"}, {"javascript", "js"}, {"jsx", "jsx"}, {"mjs", "mjs"}, {"ts", "ts"}, {"typescript", "ts"},
        {"tsx", "tsx"}, {"go", "go"}, {"golang", "go"}, {"rust", "rs"}, {"rs", "rs"}, {"php", "php"},
        {"dart", "dart"}, {"glsl", "glsl"}, {"hlsl", "hlsl"}, {"cuda", "cu"}, {"cu", "cu"}, {"scala", "scala"},
        {"qml", "qml"}, {"zig", "zig"}, {"bash", "sh"}, {"sh", "sh"}, {"shell", "sh"}, {"zsh", "zsh"},
        {"powershell", "ps1"}, {"ps1", "ps1"}, {"pwsh", "ps1"}, {"bat", "bat"}, {"cmd", "cmd"}, {"batch", "bat"},
        {"ruby", "rb"}, {"rb", "rb"}, {"yaml", "yaml"}, {"yml", "yml"}, {"toml", "toml"}, {"ini", "ini"},
        {"r", "r"}, {"perl", "pl"}, {"lua", "lua"}, {"sql", "sql"}, {"html", "html"}, {"htm", "html"},
        {"xml", "xml"}, {"svg", "svg"}, {"vue", "vue"}, {"css", "css"}, {"scss", "scss"}, {"json", "json"},
        {"markdown", "md"}, {"md", "md"}, {"csv", "csv"}, {"gdscript", "gd"}, {"cmake", "cmake"},
        {"dockerfile", "Dockerfile"}, {"makefile", "mk"}, {"haskell", "hs"}, {"diff", "diff"}};
    return suffixes.value(language.toLower(), QStringLiteral("txt"));
}

void Markdown::copy(const QString& text) {
    QGuiApplication::clipboard()->setText(text);
}

QString Markdown::saveText(const QUrl& file, const QString& text) {
    QFile out(file.isLocalFile() ? file.toLocalFile() : file.toString());
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return out.errorString();
    const QByteArray bytes = text.toUtf8() + (text.endsWith(QLatin1Char('\n')) ? "" : "\n");
    if (out.write(bytes) != bytes.size())
        return out.errorString();
    return {};
}

}
