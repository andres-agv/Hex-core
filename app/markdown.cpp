#include "markdown.hpp"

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

namespace hexui {

namespace {
// En píxeles de pantalla.
constexpr int kParagraphGap = 12;   // entre párrafos
constexpr int kItemGap = 5;         // entre elementos de una lista
constexpr int kListStep = 26;       // lo que se mete cada nivel de lista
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

QString Markdown::toHtml(const QString& markdown, bool light, const QString& link, const QString& fade) {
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
            letter.setPosition(last - i + 1, QTextCursor::KeepAnchor);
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

// ---- Los bloques de código ----

namespace {

// Lo que es cada letra del código, para darle color.
enum Kind : unsigned char { Plain, Keyword, Type, Function, String, Number, Comment, Directive };

// Colores apagados, que se lean sobre el fondo del bloque sin saltar a la vista:
// unos para los temas oscuros y otros, más hondos, para el claro.
const char* color(Kind kind, bool light) {
    if (light) {
        switch (kind) {
        case Keyword: return "#8a4fb8";
        case Type: return "#1f7a99";
        case Function: return "#8f6210";
        case String: return "#3b7a28";
        case Number: return "#b0552a";
        case Comment: return "#86878b";
        case Directive: return "#a8456b";
        default: return nullptr;
        }
    }
    switch (kind) {
    case Keyword: return "#c3a6e0";
    case Type: return "#86c3d6";
    case Function: return "#dcc08f";
    case String: return "#a7cc8e";
    case Number: return "#e0a37f";
    case Comment: return "#6f706c";
    case Directive: return "#d39bb0";
    default: return nullptr;
    }
}

enum class Family { Plain, CLike, Python, Shell, Sql, Lua, Markup, Css, Json };

struct Syntax {
    Family family = Family::Plain;
    QStringList lineComments;
    QString blockOpen, blockClose;
    bool backticks = false;      // `…` es una cadena
    bool tripleQuotes = false;   // """…""" y '''…'''
    bool directives = false;     // #include, #define… al principio de la línea
    bool decorators = false;     // @algo
    bool variables = false;      // $ALGO
    bool upperIsType = false;    // Lo que empieza en mayúscula es un tipo
    bool caseless = false;       // Las palabras clave valen en mayúsculas y minúsculas
    QSet<QString> keywords;
    QSet<QString> types;
};

QSet<QString> words(const char* list) {
    QSet<QString> set;
    for (const QString& word : QString::fromLatin1(list).split(QLatin1Char(' '), Qt::SkipEmptyParts))
        set.insert(word);
    return set;
}

Family familyOf(const QString& language) {
    const QString l = language.toLower();
    static const QSet<QString> clike = words(
        "c cpp c++ cc cxx h hpp hxx ino arduino cs csharp c# java kotlin kt swift js javascript jsx mjs ts typescript "
        "tsx go golang rust rs php dart glsl hlsl cuda cu scala groovy gradle objc objective-c qml zig v solidity");
    static const QSet<QString> python = words("python py python3 py3 gdscript");
    static const QSet<QString> shell = words(
        "bash sh shell zsh fish console powershell ps1 pwsh ruby rb yaml yml toml ini conf cfg r perl pl makefile "
        "make cmake dockerfile docker nix elixir ex exs bat cmd batch");
    static const QSet<QString> sql = words("sql mysql postgres postgresql sqlite plsql tsql haskell hs");
    static const QSet<QString> lua = words("lua luau");
    static const QSet<QString> markup = words("html htm xml svg xhtml vue svelte xaml plist");
    static const QSet<QString> css = words("css scss sass less");
    static const QSet<QString> json = words("json jsonc json5 geojson");
    static const QSet<QString> plain = words("text txt plaintext plain output log diff md markdown csv");
    if (clike.contains(l)) return Family::CLike;
    if (python.contains(l)) return Family::Python;
    if (shell.contains(l)) return Family::Shell;
    if (sql.contains(l)) return Family::Sql;
    if (lua.contains(l)) return Family::Lua;
    if (markup.contains(l)) return Family::Markup;
    if (css.contains(l)) return Family::Css;
    if (json.contains(l)) return Family::Json;
    if (plain.contains(l)) return Family::Plain;
    // Sin lenguaje, o uno que no se conoce: casi siempre algo de la familia de C.
    return Family::CLike;
}

Syntax syntaxOf(const QString& language) {
    Syntax s;
    s.family = familyOf(language);
    const QString l = language.toLower();
    switch (s.family) {
    case Family::CLike:
        s.lineComments = {QStringLiteral("//")};
        s.blockOpen = QStringLiteral("/*");
        s.blockClose = QStringLiteral("*/");
        s.backticks = true;
        s.directives = true;
        s.decorators = true;
        s.upperIsType = true;
        if (l == QLatin1String("php"))
            s.lineComments << QStringLiteral("#"), s.variables = true;
        s.keywords = words(
            "if else for while do switch case default break continue return goto try catch throw throws finally new "
            "delete class struct union enum namespace using typedef template typename public private protected "
            "internal virtual override final static const constexpr consteval volatile extern inline sizeof alignof "
            "decltype auto mutable explicit friend operator noexcept true false nullptr NULL this import package "
            "export from function var let async await yield interface implements extends instanceof typeof in of "
            "fn mut impl trait pub mod use crate self Self match loop where unsafe move ref dyn func go defer chan "
            "map range type select fallthrough val fun object when is as null undefined super readonly abstract "
            "sealed record get set out lazy guard let defer echo require include signal property readonly");
        s.types = words(
            "void int char short long float double bool boolean byte unsigned signed size_t ssize_t uint8_t "
            "uint16_t uint32_t uint64_t int8_t int16_t int32_t int64_t string String str usize isize u8 u16 u32 u64 "
            "i8 i16 i32 i64 f32 f64 number any never unknown object symbol bigint wchar_t char8_t char16_t char32_t "
            "rune error uint uintptr float32 float64 complex64 complex128 vec2 vec3 vec4 mat4 real");
        break;
    case Family::Python:
        s.lineComments = {QStringLiteral("#")};
        s.tripleQuotes = true;
        s.decorators = true;
        s.upperIsType = true;
        s.keywords = words(
            "def class if elif else for while in not and or is return import from as with try except finally raise "
            "pass break continue lambda yield global nonlocal assert del None True False async await match case "
            "self cls extends func var const signal");
        s.types = words("int float str bool bytes list dict set tuple object complex bytearray frozenset");
        break;
    case Family::Shell:
        s.lineComments = {QStringLiteral("#")};
        s.backticks = l == QLatin1String("bash") || l == QLatin1String("sh") || l == QLatin1String("zsh")
                      || l == QLatin1String("shell");
        s.variables = true;
        if (l == QLatin1String("powershell") || l == QLatin1String("ps1") || l == QLatin1String("pwsh"))
            s.blockOpen = QStringLiteral("<#"), s.blockClose = QStringLiteral("#>"), s.caseless = true;
        if (l == QLatin1String("bat") || l == QLatin1String("cmd") || l == QLatin1String("batch"))
            s.lineComments = {QStringLiteral("::"), QStringLiteral("REM ")}, s.caseless = true;
        s.keywords = words(
            "if then else elif fi for in do done while until case esac function return local export readonly "
            "declare set unset source exit shift true false def end class module require unless begin rescue "
            "ensure yield nil self param foreach switch break continue try catch finally throw goto call echo "
            "setlocal endlocal not exist defined");
        break;
    case Family::Sql:
        s.lineComments = {QStringLiteral("--")};
        s.blockOpen = QStringLiteral("/*");
        s.blockClose = QStringLiteral("*/");
        s.caseless = l != QLatin1String("haskell") && l != QLatin1String("hs");
        s.keywords = words(
            "select from where insert into values update set delete create table drop alter add column join left "
            "right inner outer full cross on and or not null is in as order by group having limit offset primary "
            "key foreign references index unique distinct union all default exists between like case when then "
            "else end begin commit rollback transaction view trigger returns return if declare asc desc constraint "
            "check true false with recursive module where import data type class instance let do of");
        s.types = words("integer int bigint smallint text varchar char boolean bool real float double numeric "
                        "decimal date time timestamp blob serial uuid json jsonb");
        break;
    case Family::Lua:
        s.lineComments = {QStringLiteral("--")};
        s.keywords = words("local function end if then else elseif for in do while repeat until return nil true "
                           "false and or not break goto self");
        break;
    case Family::Markup:
        s.blockOpen = QStringLiteral("<!--");
        s.blockClose = QStringLiteral("-->");
        break;
    case Family::Css:
        s.blockOpen = QStringLiteral("/*");
        s.blockClose = QStringLiteral("*/");
        s.keywords = words("important media import keyframes from to and not only screen root");
        break;
    case Family::Json:
        s.keywords = words("true false null");
        break;
    case Family::Plain:
        break;
    }
    return s;
}

bool isWordStart(QChar c) { return c.isLetter() || c == QLatin1Char('_'); }
bool isWordPart(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }

QList<Kind> classify(const QString& code, const Syntax& s) {
    QList<Kind> kinds(code.size(), Plain);
    if (s.family == Family::Plain)
        return kinds;
    const qsizetype n = code.size();
    auto mark = [&](qsizetype from, qsizetype to, Kind kind) {
        for (qsizetype k = from; k < qMin(to, n); ++k)
            kinds[k] = kind;
    };
    auto lineEnd = [&](qsizetype from) {
        const qsizetype end = code.indexOf(QLatin1Char('\n'), from);
        return end < 0 ? n : end;
    };
    auto atLineStart = [&](qsizetype at) {
        for (qsizetype k = at - 1; k >= 0 && code[k] != QLatin1Char('\n'); --k)
            if (!code[k].isSpace())
                return false;
        return true;
    };
    bool inTag = false;  // en HTML: entre «<» y «>»
    qsizetype i = 0;
    while (i < n) {
        const QChar c = code[i];
        // Comentarios de bloque.
        if (!s.blockOpen.isEmpty() && code.mid(i, s.blockOpen.size()) == s.blockOpen) {
            const qsizetype close = code.indexOf(s.blockClose, i + s.blockOpen.size());
            const qsizetype end = close < 0 ? n : close + s.blockClose.size();
            mark(i, end, Comment);
            i = end;
            continue;
        }
        // Comentarios de línea. «#» solo cuenta si empieza palabra (en el shell,
        // $# o a#b no lo son).
        bool comment = false;
        for (const QString& start : s.lineComments) {
            if (code.mid(i, start.size()).compare(start, s.caseless ? Qt::CaseInsensitive : Qt::CaseSensitive) != 0)
                continue;
            if (start == QLatin1String("#") && i > 0 && !code[i - 1].isSpace())
                continue;
            if (start.at(0).isLetter() && !atLineStart(i))
                continue;
            comment = true;
            break;
        }
        if (comment) {
            const qsizetype end = lineEnd(i);
            mark(i, end, Comment);
            i = end;
            continue;
        }
        // #include, #define…
        if (s.directives && c == QLatin1Char('#') && atLineStart(i)) {
            qsizetype end = lineEnd(i);
            const qsizetype slash = code.indexOf(QLatin1String("//"), i);
            if (slash >= 0 && slash < end)
                end = slash;
            mark(i, end, Directive);
            i = end;
            continue;
        }
        if (s.decorators && c == QLatin1Char('@') && i + 1 < n && isWordStart(code[i + 1])) {
            qsizetype end = i + 1;
            while (end < n && (isWordPart(code[end]) || code[end] == QLatin1Char('.')))
                ++end;
            mark(i, end, Directive);
            i = end;
            continue;
        }
        // HTML: las etiquetas y, dentro de ellas, sus atributos.
        if (s.family == Family::Markup) {
            if (c == QLatin1Char('<')) {
                qsizetype end = i + 1;
                if (end < n && (code[end] == QLatin1Char('/') || code[end] == QLatin1Char('!')
                                || code[end] == QLatin1Char('?')))
                    ++end;
                while (end < n && (isWordPart(code[end]) || code[end] == QLatin1Char('-') || code[end] == QLatin1Char(':')))
                    ++end;
                mark(i + 1, end, Keyword);
                inTag = true;
                i = end;
                continue;
            }
            if (c == QLatin1Char('>')) {
                inTag = false;
                ++i;
                continue;
            }
            if (!inTag) {
                ++i;
                continue;
            }
        }
        // Cadenas.
        if (s.tripleQuotes && (code.mid(i, 3) == QLatin1String("\"\"\"") || code.mid(i, 3) == QLatin1String("'''"))) {
            const qsizetype close = code.indexOf(code.mid(i, 3), i + 3);
            const qsizetype end = close < 0 ? n : close + 3;
            mark(i, end, String);
            i = end;
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')
            || (s.backticks && c == QLatin1Char('`'))) {
            // Un apóstrofo pegado a una palabra (don't, el 'a de Rust) no abre cadena.
            if (c == QLatin1Char('\'') && i > 0 && isWordPart(code[i - 1])) {
                ++i;
                continue;
            }
            const bool multiline = c == QLatin1Char('`');
            qsizetype end = i + 1;
            while (end < n && code[end] != c) {
                if (code[end] == QLatin1Char('\\') && s.family != Family::Shell)
                    ++end;
                else if (code[end] == QLatin1Char('\n') && !multiline)
                    break;
                ++end;
            }
            end = qMin(end + 1, n);
            mark(i, end, String);
            i = end;
            continue;
        }
        if (s.variables && c == QLatin1Char('$') && i + 1 < n) {
            qsizetype end = i + 1;
            if (code[end] == QLatin1Char('{')) {
                const qsizetype close = code.indexOf(QLatin1Char('}'), end);
                end = close < 0 ? end : close + 1;
            } else {
                while (end < n && isWordPart(code[end]))
                    ++end;
            }
            if (end > i + 1) {
                mark(i, end, Type);
                i = end;
                continue;
            }
        }
        // Números: no los que van pegados a una palabra (x1, utf8).
        if (c.isDigit() && (i == 0 || !isWordPart(code[i - 1]))) {
            qsizetype end = i + 1;
            while (end < n && (isWordPart(code[end]) || (code[end] == QLatin1Char('.') && end + 1 < n && code[end + 1].isDigit())))
                ++end;
            mark(i, end, Number);
            i = end;
            continue;
        }
        if (s.family == Family::Css && c == QLatin1Char('#') && i + 1 < n && code[i + 1].isLetterOrNumber()) {
            qsizetype end = i + 1;
            while (end < n && isWordPart(code[end]))
                ++end;
            mark(i, end, Number);
            i = end;
            continue;
        }
        if (isWordStart(c)) {
            qsizetype end = i + 1;
            while (end < n && (isWordPart(code[end]) || (s.family == Family::Css && code[end] == QLatin1Char('-'))
                               || (s.family == Family::Markup && code[end] == QLatin1Char('-'))))
                ++end;
            const QString word = code.mid(i, end - i);
            qsizetype next = end;
            while (next < n && (code[next] == QLatin1Char(' ') || code[next] == QLatin1Char('\t')))
                ++next;
            Kind kind = Plain;
            if (s.family == Family::Markup)
                kind = Type;  // un atributo
            else if (s.keywords.contains(s.caseless ? word.toLower() : word))
                kind = Keyword;
            else if (s.types.contains(s.caseless ? word.toLower() : word))
                kind = Type;
            else if (next < n && code[next] == QLatin1Char('(') && s.family != Family::Css)
                kind = Function;
            else if (s.family == Family::Css && next < n && code[next] == QLatin1Char(':'))
                kind = Type;  // una propiedad
            else if (s.upperIsType && word.at(0).isUpper() && word.size() > 1)
                kind = Type;
            mark(i, end, kind);
            i = end;
            continue;
        }
        ++i;
    }
    return kinds;
}

QString escaped(QStringView text) {
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        if (c == QLatin1Char('<'))
            out += QLatin1String("&lt;");
        else if (c == QLatin1Char('>'))
            out += QLatin1String("&gt;");
        else if (c == QLatin1Char('&'))
            out += QLatin1String("&amp;");
        else if (c == QLatin1Char('\t'))
            out += QLatin1String("    ");
        else
            out += c;
    }
    return out;
}

}

QString Markdown::highlight(const QString& code, const QString& language, bool light) {
    const QList<Kind> kinds = classify(code, syntaxOf(language));
    // Una línea por párrafo, con los espacios tal cual y partiendo las largas.
    QString html;
    qsizetype start = 0;
    while (start <= code.size()) {
        qsizetype end = code.indexOf(QLatin1Char('\n'), start);
        if (end < 0)
            end = code.size();
        html += QLatin1String("<p style=\"margin:0; white-space:pre-wrap;\">");
        if (end == start)
            html += QLatin1Char(' ');
        qsizetype run = start;
        while (run < end) {
            qsizetype runEnd = run + 1;
            while (runEnd < end && kinds[runEnd] == kinds[run])
                ++runEnd;
            const QString piece = escaped(QStringView(code).mid(run, runEnd - run));
            if (const char* c = color(kinds[run], light)) {
                html += QStringLiteral("<span style=\"color:%1;%2\">%3</span>")
                            .arg(QLatin1String(c),
                                 kinds[run] == Comment ? QLatin1String(" font-style:italic;") : QLatin1String(""),
                                 piece);
            } else {
                html += piece;
            }
            run = runEnd;
        }
        html += QLatin1String("</p>");
        if (end == code.size())
            break;
        start = end + 1;
    }
    return html;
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

QVariantList Markdown::pieces(const QString& markdown, bool light, const QString& link, const QString& fade) {
    static const QRegularExpression open(QStringLiteral("^([ \\t]*)(`{3,}|~{3,})[ \\t]*([^`\\s]*)"));
    QVariantList out;
    QStringList text;
    auto flushText = [&](bool last = false) {
        const QString joined = text.join(QLatin1Char('\n'));
        text.clear();
        if (joined.trimmed().isEmpty())
            return;
        out.append(QVariantMap{{QStringLiteral("code"), false}, {QStringLiteral("html"), toHtml(joined, light, link, last ? fade : QString())}});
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
        out.append(QVariantMap{{QStringLiteral("code"), true},
                               {QStringLiteral("text"), source},
                               {QStringLiteral("language"), language},
                               {QStringLiteral("columns"), columns},
                               {QStringLiteral("html"), highlight(source, language, light)}});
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
