#include "hexcore/web_text.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>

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
        for (const char* tag : {"article", "aside", "blockquote", "br", "div", "figcaption", "footer", "h1", "h2",
                                "h3", "h4", "h5", "h6", "header", "li", "main", "nav", "p", "pre", "section",
                                "table", "td", "th", "tr", "ul", "ol", "title"})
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

// Cada línea sin espacio de sobra, y fuera las vacías.
QString tidyLines(const QString& text) {
    QStringList lines;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        const QString clean = line.simplified();
        if (!clean.isEmpty())
            lines.append(clean);
    }
    return lines.join(QLatin1Char('\n'));
}

bool inSubnet(const QHostAddress& address, const char* subnet) {
    return address.isInSubnet(QHostAddress::parseSubnet(QLatin1String(subnet)));
}

}

WebPage htmlToText(const QString& html) {
    WebPage page;
    QString text, title;
    bool inTitle = false;
    const QStringView all(html);
    qsizetype at = 0;
    const auto add = [&](QStringView piece) {
        // Un salto de línea en el HTML es un espacio; las líneas las dan los bloques.
        QString decoded = decodeEntities(piece);
        decoded.replace(QChar(0x0A), QLatin1Char(' ')).replace(QChar(0x0D), QLatin1Char(' '));
        text += decoded;
        if (inTitle)
            title += decoded;
    };
    while (at < all.size()) {
        const qsizetype open = all.indexOf(QLatin1Char('<'), at);
        if (open < 0) {
            add(all.mid(at));
            break;
        }
        add(all.mid(at, open - at));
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
                add(all.mid(open, 1));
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
        if (name == QLatin1String("title"))
            inTitle = !closing && title.isEmpty();
        if (blockTags().contains(name))
            text += QLatin1Char('\n');
    }
    page.title = title.simplified();
    page.text = tidyLines(text);
    return page;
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
    return inSubnet(address, "2000::/3") && !inSubnet(address, "2001:db8::/32");
}

}
