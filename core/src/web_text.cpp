#include "hexcore/web_text.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>

#include <algorithm>

namespace hexcore {

namespace {

QString tr(const char* text) {
    return QCoreApplication::translate("hexcore", text);
}

const QSet<QString>& skippedTags() {
    static const QSet<QString> tags{QStringLiteral("script"), QStringLiteral("style"), QStringLiteral("svg"),
                                    QStringLiteral("noscript"), QStringLiteral("template")};
    return tags;
}

const QSet<QString>& blockTags() {
    static const QSet<QString> tags = [] {
        QSet<QString> set;
        // Las celdas no: una fila de tabla es una línea, con sus celdas separadas.
        for (const char* tag : {"article", "aside", "blockquote", "br", "div", "figcaption", "footer", "h1", "h2",
                                "h3", "h4", "h5", "h6", "header", "li", "main", "nav", "p", "pre", "section",
                                "table", "tr", "ul", "ol", "title", "dt", "dd", "hr"})
            set.insert(QLatin1String(tag));
        return set;
    }();
    return tags;
}

const QHash<QString, QChar>& entities() {
    static const QHash<QString, QChar> table = [] {
        QHash<QString, QChar> map;
        const struct { const char* name; char16_t code; } known[] = {
            {"amp", u'&'}, {"lt", u'<'}, {"gt", u'>'}, {"quot", u'"'}, {"apos", u'\''}, {"nbsp", u' '},
            {"aacute", u'á'}, {"eacute", u'é'}, {"iacute", u'í'}, {"oacute", u'ó'}, {"uacute", u'ú'},
            {"Aacute", u'Á'}, {"Eacute", u'É'}, {"Iacute", u'Í'}, {"Oacute", u'Ó'}, {"Uacute", u'Ú'},
            {"ntilde", u'ñ'}, {"Ntilde", u'Ñ'}, {"uuml", u'ü'}, {"Uuml", u'Ü'}, {"ccedil", u'ç'},
            {"iexcl", u'¡'}, {"iquest", u'¿'}, {"euro", u'€'}, {"copy", u'©'}, {"reg", u'®'},
            {"mdash", u'—'}, {"ndash", u'–'}, {"hellip", u'…'}, {"laquo", u'«'}, {"raquo", u'»'},
            {"ldquo", u'“'}, {"rdquo", u'”'}, {"lsquo", u'‘'}, {"rsquo", u'’'}, {"middot", u'·'},
            {"deg", u'°'}, {"bull", u'•'}, {"times", u'×'},
        };
        for (const auto& entity : known)
            map.insert(QLatin1String(entity.name), QChar(entity.code));
        return map;
    }();
    return table;
}

// «&amp;», «&#233;», «&#xE9;»… por su carácter. Lo que no se reconoce se deja.
QString decodeEntities(QStringView text) {
    QString out;
    out.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c != QLatin1Char('&')) {
            out += c;
            continue;
        }
        const qsizetype end = text.indexOf(QLatin1Char(';'), i + 1);
        if (end < 0 || end - i > 10) {
            out += c;
            continue;
        }
        const QStringView name = text.mid(i + 1, end - i - 1);
        if (name.startsWith(QLatin1Char('#'))) {
            const bool hex = name.size() > 1 && name.at(1).toLower() == QLatin1Char('x');
            bool ok = false;
            const uint code = name.mid(hex ? 2 : 1).toUInt(&ok, hex ? 16 : 10);
            if (ok && code > 0 && code <= 0x10FFFF) {
                out += QString::fromUcs4(reinterpret_cast<const char32_t*>(&code), 1);
                i = end;
                continue;
            }
        } else if (const auto found = entities().constFind(name.toString()); found != entities().constEnd()) {
            out += *found;
            i = end;
            continue;
        }
        out += c;
    }
    return out;
}

// Lo que no es el contenido de la página: menús, cabeceras y pies del sitio,
// avisos de cookies, botones de compartir, barras laterales, formularios… Se
// reconoce por la etiqueta, por su papel (`role`) o por cómo la nombra la
// página (`class`, `id`); y lo oculto, por sus atributos.
struct Attributes {
    QStringList names;   // los nombres de `class` e `id`, en minúsculas
    QString role;
    bool hidden = false;
};

Attributes readAttributes(const QString& tag) {
    static const QRegularExpression attribute(
        QStringLiteral(R"re(([\w:-]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'>]+)))?)re"));
    Attributes out;
    QRegularExpressionMatchIterator found = attribute.globalMatch(tag);
    while (found.hasNext()) {
        const QRegularExpressionMatch match = found.next();
        const QString name = match.captured(1).toLower();
        const QString value = (match.captured(2) + match.captured(3) + match.captured(4)).trimmed().toLower();
        if (name == QLatin1String("class") || name == QLatin1String("id"))
            out.names += value.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        else if (name == QLatin1String("role"))
            out.role = value;
        else if (name == QLatin1String("hidden"))
            out.hidden = true;
        else if (name == QLatin1String("aria-hidden"))
            out.hidden = out.hidden || value == QLatin1String("true");
        else if (name == QLatin1String("style")) {
            const QString style = QString(value).remove(QLatin1Char(' '));
            out.hidden = out.hidden || style.contains(QLatin1String("display:none")) ||
                         style.contains(QLatin1String("visibility:hidden"));
        }
    }
    return out;
}

bool boilerplateName(const QStringList& names) {
    static const QSet<QString> whole{
        QStringLiteral("site-header"), QStringLiteral("masthead"), QStringLiteral("topbar"),
        QStringLiteral("top-bar"), QStringLiteral("skip-link"), QStringLiteral("sr-only"),
        QStringLiteral("visually-hidden"), QStringLiteral("screen-reader-text")};
    static const QSet<QString> parts = [] {
        QSet<QString> set;
        for (const char* part : {"cookie", "cookies", "consent", "gdpr", "newsletter", "subscribe", "share",
                                 "sharing", "social", "breadcrumb", "breadcrumbs", "sidebar", "navbar", "nav",
                                 "navigation", "menu", "footer", "related", "comments", "advert",
                                 "advertisement", "ad", "ads", "popup", "modal", "paywall"})
            set.insert(QLatin1String(part));
        return set;
    }();
    static const QRegularExpression separator(QStringLiteral("[-_]"));
    for (const QString& name : names) {
        if (whole.contains(name))
            return true;
        for (const QString& part : name.split(separator, Qt::SkipEmptyParts))
            if (parts.contains(part))
                return true;
    }
    return false;
}

// La cabecera de un artículo trae su título: solo sobra la del sitio.
bool isBoilerplate(const QString& tag, const Attributes& attributes, bool inContent) {
    static const QSet<QString> tags{
        QStringLiteral("nav"), QStringLiteral("aside"), QStringLiteral("form"), QStringLiteral("button"),
        QStringLiteral("select"), QStringLiteral("dialog"), QStringLiteral("iframe"), QStringLiteral("menu"),
        QStringLiteral("footer")};
    static const QSet<QString> roles{
        QStringLiteral("navigation"), QStringLiteral("banner"), QStringLiteral("contentinfo"),
        QStringLiteral("complementary"), QStringLiteral("search"), QStringLiteral("dialog"),
        QStringLiteral("alertdialog"), QStringLiteral("menu"), QStringLiteral("menubar")};
    if (tags.contains(tag) || (tag == QLatin1String("header") && !inContent))
        return true;
    return attributes.hidden || roles.contains(attributes.role) || boilerplateName(attributes.names);
}

// Etiquetas sin cierre: no tienen nada dentro que quitar.
bool isVoid(const QString& tag) {
    static const QSet<QString> tags = [] {
        QSet<QString> set;
        for (const char* name : {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta",
                                 "source", "track", "wbr"})
            set.insert(QLatin1String(name));
        return set;
    }();
    return tags.contains(tag);
}

// Dónde acaba (justo después de su cierre) el elemento `tag` cuya etiqueta de
// apertura termina en `from`, contando los del mismo nombre que lleve dentro;
// -1 si no se cierra.
qsizetype elementEnd(QStringView all, qsizetype from, const QString& tag) {
    int depth = 1;
    qsizetype at = from;
    while (true) {
        const qsizetype open = all.indexOf(QLatin1Char('<'), at);
        if (open < 0)
            return -1;
        qsizetype name = open + 1;
        const bool closing = name < all.size() && all.at(name) == QLatin1Char('/');
        if (closing)
            ++name;
        const qsizetype after = name + tag.size();
        if (after <= all.size() && all.mid(name, tag.size()).compare(tag, Qt::CaseInsensitive) == 0 &&
            (after == all.size() || !(all.at(after).isLetterOrNumber() || all.at(after) == QLatin1Char('-')))) {
            const qsizetype close = all.indexOf(QLatin1Char('>'), after);
            if (close < 0)
                return -1;
            if (closing) {
                if (--depth == 0)
                    return close + 1;
            } else if (all.at(close - 1) != QLatin1Char('/')) {
                ++depth;
            }
            at = close + 1;
        } else {
            at = open + 1;
        }
    }
}

// Ese trozo lleva dentro el contenido principal: no se quita aunque lo parezca.
bool holdsContent(QStringView piece) {
    return piece.contains(QLatin1String("<main"), Qt::CaseInsensitive) ||
           piece.contains(QLatin1String("<article"), Qt::CaseInsensitive) ||
           piece.contains(QLatin1String("role=\"main\""), Qt::CaseInsensitive);
}

// Una línea del texto, con lo que hace falta para decidir si se queda: cuánto
// de ella es enlace y si está dentro del contenido principal.
struct Line {
    QString text;
    int letters = 0;
    int linkLetters = 0;
    bool content = false;
    bool title = false;
    bool heading = false;   // un titular: aunque sea enlace, en una portada es lo que hay
    bool code = false;      // de un `pre`: conserva la sangría
};

struct Parsed {
    QList<Line> lines;
    QString title;
    bool hasContent = false;   // la página marca su contenido (`main`, `article`)
};

// `clean`: sin lo que no es contenido. Sin limpiar es el texto entero.
Parsed parseHtml(QStringView all, bool clean) {
    Parsed out;
    Line line;
    bool inTitle = false;
    int inLink = 0, inHeading = 0, inPre = 0;
    qsizetype contentUntil = -1;
    const auto flush = [&] {
        if (line.code) {
            while (!line.text.isEmpty() && line.text.back().isSpace())
                line.text.chop(1);
        } else {
            line.text = line.text.simplified();
        }
        if (!line.text.isEmpty() && line.letters > 0)
            out.lines.append(line);
        line = Line();
    };
    const auto add = [&](qsizetype from, qsizetype size) {
        if (size <= 0)
            return;
        QString decoded = decodeEntities(all.mid(from, size));
        decoded.remove(QChar(0x0D));
        if (inPre > 0) {
            // En un `pre` cada línea es una línea, con su sangría.
            const QStringList parts = decoded.split(QChar(0x0A));
            for (qsizetype i = 0; i < parts.size(); ++i) {
                if (i > 0)
                    flush();
                line.code = true;
                line.text += parts[i];
                for (const QChar c : parts[i])
                    if (!c.isSpace())
                        ++line.letters;
                if (from < contentUntil)
                    line.content = true;
            }
            return;
        }
        // Un salto de línea en el HTML es un espacio; las líneas las dan los bloques.
        decoded.replace(QChar(0x0A), QLatin1Char(' '));
        int letters = 0;
        for (const QChar c : std::as_const(decoded))
            if (!c.isSpace())
                ++letters;
        line.text += decoded;
        if (letters == 0)
            return;
        line.letters += letters;
        if (inLink > 0)
            line.linkLetters += letters;
        if (inHeading > 0)
            line.heading = true;
        if (from < contentUntil)
            line.content = true;
        if (inTitle) {
            out.title += decoded;
            line.title = true;
        }
    };
    qsizetype at = 0;
    while (at < all.size()) {
        const qsizetype open = all.indexOf(QLatin1Char('<'), at);
        if (open < 0) {
            add(at, all.size() - at);
            break;
        }
        add(at, open - at);
        if (all.mid(open, 4) == QLatin1String("<!--")) {
            const qsizetype end = all.indexOf(QLatin1String("-->"), open + 4);
            at = end < 0 ? all.size() : end + 3;
            continue;
        }
        const qsizetype close = all.indexOf(QLatin1Char('>'), open + 1);
        if (close < 0)
            break;   // una etiqueta a medias al final
        qsizetype nameAt = open + 1;
        const bool closing = nameAt < close && all.at(nameAt) == QLatin1Char('/');
        if (closing)
            ++nameAt;
        qsizetype nameEnd = nameAt;
        while (nameEnd < close && (all.at(nameEnd).isLetterOrNumber()))
            ++nameEnd;
        const QString name = all.mid(nameAt, nameEnd - nameAt).toString().toLower();
        at = close + 1;
        if (name.isEmpty()) {
            // Un «<» suelto en el texto («a < b»), no una etiqueta.
            if (!closing && all.at(open + 1) != QLatin1Char('!') && all.at(open + 1) != QLatin1Char('?')) {
                add(open, 1);
                at = open + 1;
            }
            continue;
        }
        if (!closing && skippedTags().contains(name)) {
            // Su contenido no es texto de la página: se salta hasta donde cierra.
            const qsizetype end = all.indexOf(QString(QStringLiteral("</") + name), at, Qt::CaseInsensitive);
            const qsizetype after = end < 0 ? -1 : all.indexOf(QLatin1Char('>'), end);
            at = after < 0 ? all.size() : after + 1;
            continue;
        }
        if (clean && !closing && name != QLatin1String("html") && name != QLatin1String("body") &&
            name != QLatin1String("head") && !isVoid(name) && all.at(close - 1) != QLatin1Char('/')) {
            const Attributes attributes = readAttributes(all.mid(nameEnd, close - nameEnd).toString());
            if (name == QLatin1String("main") || name == QLatin1String("article") ||
                attributes.role == QLatin1String("main")) {
                const qsizetype end = elementEnd(all, at, name);
                contentUntil = std::max(contentUntil, end < 0 ? all.size() : end);
                out.hasContent = true;
            } else if (isBoilerplate(name, attributes, open < contentUntil)) {
                // Lo que se reconoce por cómo se llama no se quita si es media
                // página: más bien es el envoltorio de todo («has-sidebar»).
                const bool byTag = name == QLatin1String("nav") || name == QLatin1String("aside") ||
                                   name == QLatin1String("footer") || name == QLatin1String("header");
                const qsizetype end = elementEnd(all, at, name);
                if (end > 0 && !holdsContent(all.mid(open, end - open)) &&
                    (byTag || (end - open) * 2 < all.size())) {
                    flush();
                    at = end;
                    continue;
                }
            }
        }
        if (name == QLatin1String("title"))
            inTitle = !closing && out.title.isEmpty();
        if (name == QLatin1String("a"))
            inLink = closing ? std::max(0, inLink - 1) : inLink + 1;
        if (name.size() == 2 && name.at(0) == QLatin1Char('h') && name.at(1) >= QLatin1Char('1') &&
            name.at(1) <= QLatin1Char('6'))
            inHeading = closing ? std::max(0, inHeading - 1) : inHeading + 1;
        if (name == QLatin1String("pre"))
            inPre = closing ? std::max(0, inPre - 1) : inPre + 1;
        if (blockTags().contains(name))
            flush();
        else if (!closing && (name == QLatin1String("td") || name == QLatin1String("th")) && line.letters > 0)
            line.text += QStringLiteral(" | ");
    }
    flush();
    return out;
}

// El texto de esas líneas. `onlyContent`: solo las del contenido principal
// (y el título). `dropLinks`: sin las líneas cortas que son casi todo enlace,
// que son menús, índices y listas de «más noticias».
QString joinLines(const QList<Line>& lines, bool onlyContent, bool dropLinks) {
    QStringList kept;
    for (const Line& line : lines) {
        if (line.title) {
            kept.append(line.text);
            continue;
        }
        if (onlyContent && !line.content)
            continue;
        if (dropLinks && !line.heading && !line.code && line.linkLetters * 10 >= line.letters * 7 &&
            line.text.size() < 120)
            continue;
        kept.append(line.text);
    }
    return kept.join(QLatin1Char('\n'));
}

bool inSubnet(const QHostAddress& address, const char* subnet) {
    return address.isInSubnet(QHostAddress::parseSubnet(QLatin1String(subnet)));
}

}

WebPage htmlToText(const QString& html) {
    WebPage page;
    const Parsed parsed = parseHtml(html, true);
    page.title = parsed.title.simplified();
    page.text = joinLines(parsed.lines, false, true);
    // Si la página marca su contenido y ahí está lo principal, solo eso.
    if (parsed.hasContent) {
        const QString content = joinLines(parsed.lines, true, true);
        if (content.size() >= 400 || content.size() * 2 >= page.text.size())
            page.text = content;
    }
    // Una página que se queda casi en nada al limpiarla (un índice, una lista
    // de enlaces) se da entera: mejor algo de ruido que nada.
    if (page.text.size() < 300) {
        const QString whole = joinLines(parseHtml(html, false).lines, false, false);
        if (whole.size() > page.text.size() * 3)
            page.text = whole;
    }
    return page;
}

QList<WebFileLink> fileLinks(const QString& html, const QUrl& base, int limit) {
    static const QSet<QString> extensions{
        QStringLiteral("pdf"), QStringLiteral("epub"), QStringLiteral("mobi"), QStringLiteral("djvu"),
        QStringLiteral("doc"), QStringLiteral("docx"), QStringLiteral("odt"), QStringLiteral("rtf"),
        QStringLiteral("xls"), QStringLiteral("xlsx"), QStringLiteral("ods"), QStringLiteral("csv"),
        QStringLiteral("ppt"), QStringLiteral("pptx"), QStringLiteral("odp"), QStringLiteral("txt"),
        QStringLiteral("zip"), QStringLiteral("7z"), QStringLiteral("rar"), QStringLiteral("tar"),
        QStringLiteral("gz"), QStringLiteral("tgz"), QStringLiteral("bz2"), QStringLiteral("xz"),
        QStringLiteral("iso"), QStringLiteral("img"), QStringLiteral("png"), QStringLiteral("jpg"),
        QStringLiteral("jpeg"), QStringLiteral("gif"), QStringLiteral("webp"), QStringLiteral("svg"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("mp3"), QStringLiteral("flac"),
        QStringLiteral("ogg"), QStringLiteral("wav"), QStringLiteral("m4a"), QStringLiteral("mp4"),
        QStringLiteral("mkv"), QStringLiteral("webm"), QStringLiteral("avi"), QStringLiteral("mov"),
        QStringLiteral("exe"), QStringLiteral("msi"), QStringLiteral("dmg"), QStringLiteral("pkg"),
        QStringLiteral("deb"), QStringLiteral("rpm"), QStringLiteral("appimage"), QStringLiteral("apk"),
        QStringLiteral("jar"), QStringLiteral("bin"), QStringLiteral("gguf"), QStringLiteral("safetensors")};
    static const QRegularExpression anchor(QStringLiteral(R"re(<a\b[^>]*?\bhref\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'>]+)))re"),
                                           QRegularExpression::CaseInsensitiveOption);
    QList<WebFileLink> links;
    QSet<QString> seen;
    QRegularExpressionMatchIterator found = anchor.globalMatch(html);
    while (found.hasNext() && links.size() < limit) {
        const QRegularExpressionMatch match = found.next();
        const QString target = decodeEntities(match.captured(1) + match.captured(2) + match.captured(3)).trimmed();
        if (target.isEmpty() || target.startsWith(QLatin1Char('#')))
            continue;
        QUrl url = base.resolved(QUrl(target));
        url.setFragment({});
        if ((url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) || url.host().isEmpty())
            continue;
        const QString name = url.fileName(QUrl::FullyDecoded);
        const QString extension = name.section(QLatin1Char('.'), -1).toLower();
        if (!name.contains(QLatin1Char('.')) || !extensions.contains(extension))
            continue;
        const QString address = url.toString(QUrl::FullyEncoded);
        if (seen.contains(address))
            continue;
        seen.insert(address);
        links.append({name, address});
    }
    return links;
}

QList<WebResult> parseDuckResults(const QString& html, int limit) {
    static const QRegularExpression link(
        QStringLiteral(R"re(<a\b([^>]*\bclass\s*=\s*"[^"]*\bresult__a\b[^"]*"[^>]*)>(.*?)</a>)re"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression href(QStringLiteral(R"re(\bhref\s*=\s*"([^"]*)")re"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression snippet(
        QStringLiteral(R"re(<(\w+)\b[^>]*\bclass\s*=\s*"[^"]*\bresult__snippet\b[^"]*"[^>]*>(.*?)</\1>)re"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    QList<WebResult> results;
    QRegularExpressionMatchIterator links = link.globalMatch(html);
    QRegularExpressionMatch current = links.hasNext() ? links.next() : QRegularExpressionMatch();
    while (current.hasMatch() && results.size() < limit) {
        const QRegularExpressionMatch next = links.hasNext() ? links.next() : QRegularExpressionMatch();
        WebResult result;
        result.title = htmlToText(current.captured(2)).text.simplified();
        QString target = decodeEntities(href.match(current.captured(1)).captured(1));
        if (target.startsWith(QLatin1String("//")))
            target.prepend(QLatin1String("https:"));
        QUrl url(target);
        // El buscador enlaza a través de sí mismo: la dirección de verdad va en `uddg`.
        if (url.host().endsWith(QLatin1String("duckduckgo.com"))) {
            const QString real = QUrlQuery(url).queryItemValue(QStringLiteral("uddg"), QUrl::FullyDecoded);
            url = QUrl(real);
        }
        result.url = url.toString();
        // El resumen es el que queda entre este enlace y el siguiente resultado.
        const QRegularExpressionMatch summary = snippet.match(html, current.capturedEnd());
        if (summary.hasMatch() && (!next.hasMatch() || summary.capturedStart() < next.capturedStart()))
            result.snippet = htmlToText(summary.captured(2)).text.simplified();
        // Los anuncios siguen apuntando al buscador.
        const bool ad = url.host().endsWith(QLatin1String("duckduckgo.com"));
        if (!ad && url.isValid() && !url.host().isEmpty() && !result.title.isEmpty())
            results.append(result);
        current = next;
    }
    return results;
}

bool looksLikeBotWall(const WebPage& page) {
    static const QRegularExpression wall(
        QStringLiteral("protected by|just a moment|attention required|access denied|captcha"
                       "|are you (?:a )?(?:robot|human)|verify (?:that )?you are human"
                       "|checking (?:if the site connection|your browser)|enable (?:javascript|cookies)"
                       "|request (?:blocked|unsuccessful)|acceso denegado|eres un robot"),
        QRegularExpression::CaseInsensitiveOption);
    const QString visible = (page.title + QLatin1Char(' ') + page.text).simplified();
    return visible.size() <= 400 && wall.match(visible).hasMatch();
}

QString webUrlProblem(const QUrl& url) {
    if (!url.isValid() || url.host().isEmpty() ||
        (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")))
        return QCoreApplication::translate("hexcore", "Only public http and https addresses can be read.");
    if (!url.userName().isEmpty() || !url.password().isEmpty())
        return QCoreApplication::translate("hexcore", "Addresses with credentials in them are not read.");
    if (url.port(-1) != -1 && url.port() != 80 && url.port() != 443)
        return QCoreApplication::translate("hexcore", "Only the web ports 80 and 443 are read.");
    return {};
}

bool isPublicAddress(const QHostAddress& given) {
    QHostAddress address = given;
    // Una IPv4 metida en una IPv6 se juzga como la IPv4 que es.
    bool mapped = false;
    const quint32 v4 = address.toIPv4Address(&mapped);
    if (mapped)
        address = QHostAddress(v4);
    if (address.isNull() || address.isLoopback() || address.isLinkLocal() || address.isSiteLocal() ||
        address.isUniqueLocalUnicast() || address.isMulticast() || address.isBroadcast() ||
        address.isPrivateUse())
        return false;
    if (address.protocol() == QAbstractSocket::IPv4Protocol) {
        for (const char* reserved : {"0.0.0.0/8", "100.64.0.0/10", "192.0.0.0/24", "192.0.2.0/24",
                                     "198.18.0.0/15", "198.51.100.0/24", "203.0.113.0/24", "240.0.0.0/4"})
            if (inSubnet(address, reserved))
                return false;
        return true;
    }
    // De IPv6 solo vale el rango de direcciones globales, menos el de documentación.
    // 6to4 (2002::/16) y Teredo (2001::/32) llevan una IPv4 dentro, que puede
    // ser de la red de casa: no se juzga cuál, no se leen.
    return inSubnet(address, "2000::/3") && !inSubnet(address, "2001:db8::/32") &&
           !inSubnet(address, "2002::/16") && !inSubnet(address, "2001::/32");
}

}
