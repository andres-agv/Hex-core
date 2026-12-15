#include "hexcore/web_address.hpp"

#include <QHostAddress>
#include <QRegularExpression>
#include <QUrlQuery>

#include "hexcore/web_text.hpp"

namespace hexcore {

bool isHomeAddress(const QUrl& url) {
    QString host = url.host().toLower();
    while (host.endsWith(QLatin1Char('.')))
        host.chop(1);
    QHostAddress address;
    if (address.setAddress(host))
        return !isPublicAddress(address);
    // Un nombre sin puntos solo existe en la red de casa.
    if (!host.contains(QLatin1Char('.')))
        return true;
    for (const char* ending : {".localhost", ".local", ".lan", ".internal", ".home.arpa"})
        if (host.endsWith(QLatin1String(ending)))
            return true;
    return false;
}

bool isWebPage(const QUrl& url) {
    return url.isValid() && !url.host().isEmpty()
           && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"));
}

QUrl addressFromText(const QString& text) {
    const QString asked = text.trimmed();
    if (asked.isEmpty())
        return {};
    static const QRegularExpression spaces(QStringLiteral("\\s"));
    if (!asked.contains(spaces)) {
        const QUrl whole(asked);
        if (isWebPage(whole))
            return whole;
        // Sin «https://»: un sitio lleva punto o puerto, o es este equipo.
        static const QRegularExpression site(QStringLiteral("^(\\[[0-9a-f:.]+\\]|[^/?#:@]+)(:\\d{1,5})?([/?#].*)?$"),
                                             QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch match = site.match(asked);
        const QString host = match.captured(1);
        if (match.hasMatch() && (host.contains(QLatin1Char('.')) || host.startsWith(QLatin1Char('['))
                                 || !match.captured(2).isEmpty() || host.toLower() == QLatin1String("localhost"))) {
            QUrl url(QStringLiteral("https://") + asked);
            // En casa casi nada tiene certificado.
            if (isHomeAddress(url))
                url.setScheme(QStringLiteral("http"));
            if (isWebPage(url))
                return url;
        }
    }
    QUrl search(QStringLiteral("https://duckduckgo.com/"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(asked)));
    search.setQuery(query);
    return search;
}

}
