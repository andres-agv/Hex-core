#include "hexcore/web_client.hpp"

#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringDecoder>
#include <QUrlQuery>

#include <memory>

#include "hexcore/document.hpp"

namespace hexcore {

namespace {
const char kUserAgent[] = "Mozilla/5.0 (compatible; Hex-core/" HEXCORE_VERSION "; public-web-reader)";
const int kTimeoutMs = 12000;
const int kMaxRedirects = 6;
// De una página no se baja más que esto; lo que pase se recorta.
const qint64 kMaxPage = 8 * 1024 * 1024;
// Un PDF se lee hasta aquí: un manual con fotos pasa a menudo de los 8 MB, y
// de él solo se queda el texto.
const qint64 kMaxPdf = 64 * 1024 * 1024;
const qint64 kMaxDownload = 200 * 1024 * 1024;

QNetworkRequest request(const QUrl& url) {
    QNetworkRequest out(url);
    out.setHeader(QNetworkRequest::UserAgentHeader, QByteArray(kUserAgent));
    // Las redirecciones se siguen a mano, para comprobar cada dirección.
    out.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    out.setTransferTimeout(kTimeoutMs);
    return out;
}

// Reintentar no cambia una negativa del servidor.
QString httpProblem(int status) {
    switch (status) {
    case 401: return WebClient::tr("The site asks to sign in (HTTP 401).");
    case 403: return WebClient::tr("The site refuses automated reading (HTTP 403).");
    case 429: return WebClient::tr("The site limits automated reading (HTTP 429).");
    case 451: return WebClient::tr("The site is not available for legal reasons (HTTP 451).");
    }
    return WebClient::tr("The site answered HTTP %1.").arg(status);
}

// Por qué no contestó un buscador, dicho para la persona y para el modelo:
// reintentar no arregla una clave mala ni un cupo agotado.
QString searchProblem(const QString& engine, int status) {
    if (engine == QLatin1String("tavily")) {
        if (status == 401 || status == 403)
            return WebClient::tr("Tavily did not accept the key.");
        if (status == 429 || status == 432 || status == 433)
            return WebClient::tr("Tavily: the plan's searches are used up, or too many at once.");
    } else if (engine == QLatin1String("brave")) {
        if (status == 401 || status == 403 || status == 422)
            return WebClient::tr("Brave did not accept the key.");
        if (status == 402 || status == 429)
            return WebClient::tr("Brave: the plan's searches are used up, or too many at once.");
    } else if (engine == QLatin1String("searxng")) {
        if (status == 0)
            return WebClient::tr("The SearXNG server did not answer at that address.");
        if (status == 403)
            return WebClient::tr("SearXNG refused the search: the JSON format must be enabled on the server "
                                 "(search: formats: json).");
        if (status == 429)
            return WebClient::tr("SearXNG limits automated searches.");
        return WebClient::tr("SearXNG answered HTTP %1.").arg(status);
    }
    return WebClient::tr("The search engine did not answer.");
}

// El nombre de archivo que da el servidor: `filename*=UTF-8''…` o `filename="…"`.
// Sin carpetas: solo el nombre.
QString dispositionName(const QByteArray& header) {
    static const QRegularExpression extended(QStringLiteral(R"re(filename\*\s*=\s*([\w-]+)'[^']*'([^;]+))re"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression plain(QStringLiteral(R"re(filename\s*=\s*(?:"([^"]*)"|([^;]+)))re"),
                                          QRegularExpression::CaseInsensitiveOption);
    const QString value = QString::fromLatin1(header);
    QString name;
    const QRegularExpressionMatch coded = extended.match(value);
    if (coded.hasMatch()) {
        name = QUrl::fromPercentEncoding(coded.captured(2).trimmed().toLatin1());
    } else {
        const QRegularExpressionMatch named = plain.match(value);
        if (named.hasMatch())
            name = QString::fromUtf8((named.captured(1) + named.captured(2)).trimmed().toLatin1());
    }
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return name.section(QLatin1Char('/'), -1).trimmed();
}
}

namespace {
// `QNetworkAccessManager` trae un almacén de cookies y las devuelve en la
// petición siguiente al mismo sitio: una página leída dejaría rastro en la otra.
class NoCookies : public QNetworkCookieJar {
public:
    QList<QNetworkCookie> cookiesForUrl(const QUrl&) const override { return {}; }
    bool setCookiesFromUrl(const QList<QNetworkCookie>&, const QUrl&) override { return false; }
};
}

WebClient::WebClient(QObject* parent)
    : WebSource(parent),
      m_endpoints{{QStringLiteral("duckduckgo"), QUrl(QStringLiteral("https://html.duckduckgo.com/html/"))},
                  {QStringLiteral("tavily"), QUrl(QStringLiteral("https://api.tavily.com/search"))},
                  {QStringLiteral("brave"), QUrl(QStringLiteral("https://api.search.brave.com/res/v1/web/search"))}},
      m_urlProblem(webUrlProblem),
      m_publicAddress(isPublicAddress) {
    // Sin cookies: ni se guardan ni se mandan (el almacén pasa a ser de la red).
    m_network.setCookieJar(new NoCookies);
}

void WebClient::setChecksForTests(std::function<QString(const QUrl&)> urlProblem,
                                  std::function<bool(const QHostAddress&)> publicAddress) {
    m_urlProblem = std::move(urlProblem);
    m_publicAddress = std::move(publicAddress);
}

void WebClient::setSearchEndpoints(const QUrl& duck, const QUrl& tavily) {
    setSearchEndpoint(QStringLiteral("duckduckgo"), duck);
    setSearchEndpoint(QStringLiteral("tavily"), tavily);
}

void WebClient::setSearchEndpoint(const QString& engine, const QUrl& url) {
    m_endpoints[engine] = url;
}

void WebClient::track(QNetworkReply* reply) {
    m_replies.insert(reply);
    connect(reply, &QObject::destroyed, this, [this, reply] { m_replies.remove(reply); });
}

void WebClient::cancel() {
    ++m_epoch;
    const QSet<QNetworkReply*> pending = m_replies;
    for (QNetworkReply* reply : pending)
        reply->abort();
}

void WebClient::fetch(const QUrl& url, int hop, qint64 limit, const Done& done, bool keep) {
    Fetched failed;
    failed.url = url;
    if (hop > kMaxRedirects) {
        failed.error = tr("Too many redirections.");
        done(failed);
        return;
    }
    failed.error = m_urlProblem(url);
    if (!failed.error.isEmpty()) {
        done(failed);
        return;
    }
    const int epoch = m_epoch;
    // Todas las direcciones a las que resuelve el nombre tienen que ser públicas.
    const auto go = [this, url, hop, limit, done, epoch, keep](const QList<QHostAddress>& addresses) {
        if (epoch != m_epoch && !keep)
            return;
        Fetched out;
        out.url = url;
        if (addresses.isEmpty()) {
            out.error = tr("Could not find the site %1.").arg(url.host());
            done(out);
            return;
        }
        for (const QHostAddress& address : addresses) {
            if (!m_publicAddress(address)) {
                out.error = tr("Addresses on this computer or on the home network are not read.");
                done(out);
                return;
            }
        }
        // Se conecta a una de las direcciones que se acaban de comprobar, no
        // al nombre: si se le dejara a la red resolverlo otra vez, un nombre
        // que cambia de dirección entre una vez y otra (DNS rebinding)
        // pasaría el filtro con una pública y llevaría a una de casa. El
        // nombre viaja en `Host` y es el que se le exige al certificado.
        QHostAddress chosen = addresses.first();
        for (const QHostAddress& address : addresses) {
            if (address.protocol() == QAbstractSocket::IPv4Protocol) {
                chosen = address;
                break;
            }
        }
        QUrl target = url;
        // Una dirección IPv6 va entre corchetes dentro de una URL.
        target.setHost(chosen.protocol() == QAbstractSocket::IPv6Protocol
                           ? QLatin1Char('[') + chosen.toString() + QLatin1Char(']')
                           : chosen.toString());
        QNetworkRequest ask = request(target);
        QByteArray name = url.host(QUrl::FullyEncoded).toLatin1();
        if (name.contains(':'))
            name = '[' + name + ']';
        if (url.port(-1) != -1)
            name += ':' + QByteArray::number(url.port());
        ask.setRawHeader("Host", name);
        ask.setPeerVerifyName(url.host());
        ask.setRawHeader("Accept", "text/html,application/xhtml+xml,text/plain,application/json,"
                                   "application/pdf;q=0.9,*/*;q=0.5");
        QNetworkReply* reply = m_network.get(ask);
        if (!keep)
            track(reply);
        const auto body = std::make_shared<QByteArray>();
        const auto cut = std::make_shared<bool>(false);
        connect(reply, &QNetworkReply::readyRead, this, [reply, body, cut, limit] {
            body->append(reply->readAll());
            if (body->size() > limit) {
                body->truncate(limit);
                *cut = true;
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, body, cut, url, hop, limit, done, epoch, keep] {
            reply->deleteLater();
            if (epoch != m_epoch && !keep)
                return;
            Fetched out;
            out.url = url;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray location = reply->rawHeader("Location");
            if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) &&
                !location.isEmpty()) {
                fetch(url.resolved(QUrl(QString::fromUtf8(location))), hop + 1, limit, done, keep);
                return;
            }
            if (status >= 400) {
                out.error = httpProblem(status);
            } else if (!*cut && reply->error() != QNetworkReply::NoError) {
                out.error = tr("The site did not answer: %1").arg(reply->errorString());
            } else {
                if (!*cut)
                    body->append(reply->readAll());
                const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString();
                out.contentType = type.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
                static const QRegularExpression charset(QStringLiteral("charset\\s*=\\s*\"?([\\w.:-]+)"),
                                                        QRegularExpression::CaseInsensitiveOption);
                out.charset = charset.match(type).captured(1);
                out.body = *body;
                out.cut = *cut;
                bool known = false;
                const qint64 length = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong(&known);
                if (known && length >= 0)
                    out.length = length;
                out.fileName = dispositionName(reply->rawHeader("Content-Disposition"));
            }
            done(out);
        });
    };
    if (m_resolve) {
        go(m_resolve(url.host()));
        return;
    }
    QHostInfo::lookupHost(url.host(), this, [go](const QHostInfo& host) {
        go(host.error() == QHostInfo::NoError ? host.addresses() : QList<QHostAddress>());
    });
}

QString WebClient::decode(const Fetched& fetched) {
    QString name = fetched.charset;
    if (name.isEmpty()) {
        // Una página HTML suele decirlo ella misma al principio.
        static const QRegularExpression meta(QStringLiteral("<meta[^>]+charset\\s*=\\s*[\"']?([\\w.:-]+)"),
                                             QRegularExpression::CaseInsensitiveOption);
        name = meta.match(QString::fromLatin1(fetched.body.left(4096))).captured(1);
    }
    if (!name.isEmpty()) {
        QStringDecoder named(name.toLatin1().constData());
        if (named.isValid())
            return named.decode(fetched.body);
    }
    QStringDecoder utf8(QStringConverter::Utf8);
    const QString text = utf8.decode(fetched.body);
    return utf8.hasError() ? QString::fromLatin1(fetched.body) : text;
}

void WebClient::read(const QString& address, int maxChars) {
    fetch(QUrl(address.trimmed()), 0, kMaxPdf, [this, address, maxChars](const Fetched& fetched) {
        // Lo que no es un PDF, como de una página: hasta kMaxPage.
        Fetched got = fetched;
        const bool pdf = got.contentType == QLatin1String("application/pdf") || got.body.startsWith("%PDF-");
        if (!pdf && got.body.size() > kMaxPage) {
            got.body.truncate(kMaxPage);
            got.cut = true;
        }
        WebPage page;
        page.url = got.url.toString();
        QString error = got.error;
        const QString& type = got.contentType;
        if (!error.isEmpty()) {
            // nada que leer
        } else if (pdf) {
            Document document;
            page.pdf = true;
            page.title = QFileInfo(got.url.path()).fileName();
            if (got.cut)
                error = tr("The PDF is too large to read here.");
            else if (loadDocumentData(page.title, got.body, &document, &error))
                page.text = document.text;
        } else if (type == QLatin1String("text/html") || type == QLatin1String("application/xhtml+xml") ||
                   (type.isEmpty() && got.body.left(512).toLower().contains("<html"))) {
            const QString html = decode(got);
            const WebPage parsed = htmlToText(html);
            page.title = parsed.title;
            page.text = parsed.text;
            page.files = fileLinks(html, got.url, 15);
            if (looksLikeBotWall(page))
                error = tr("The site answered with an anti-bot check instead of its content.");
        } else if (type.startsWith(QLatin1String("text/")) || type == QLatin1String("application/json")) {
            page.text = decode(got).trimmed();
        } else {
            error = tr("This kind of file cannot be read as text (%1).").arg(type.isEmpty() ? QStringLiteral("?") : type);
        }
        if (error.isEmpty() && page.text.isEmpty())
            error = tr("The page has no readable text.");
        if (error.isEmpty() && (got.cut || page.text.size() > maxChars))
            page.text = page.text.left(maxChars) + QStringLiteral("\n[…]");
        if (!error.isEmpty())
            page.text.clear();
        emit pageRead(address, page, error);
    });
}

void WebClient::setSearchEngine(const QString& engine, const QString& credential) {
    const QString clean = credential.trimmed();
    const bool known = engine == QLatin1String("tavily") || engine == QLatin1String("brave")
                       || engine == QLatin1String("searxng");
    m_engine = known && !clean.isEmpty() ? engine : QStringLiteral("duckduckgo");
    m_credential = m_engine == QLatin1String("duckduckgo") ? QString() : clean;
}

void WebClient::search(const QString& query, int limit) {
    runSearch(m_engine, m_credential, query, limit,
              [this, query](const QList<WebResult>& results, const QString& error) {
                  emit searched(query, results, error);
              },
              false);
}

void WebClient::trySearch(const QString& engine, const QString& credential) {
    runSearch(engine, credential.trimmed(), QStringLiteral("Wikipedia"), 3,
              [this, engine](const QList<WebResult>& results, const QString& error) {
                  emit tried(engine, results.size(), error);
              },
              true);
}

void WebClient::runSearch(const QString& engine, const QString& credential, const QString& query, int limit,
                          const Found& found, bool keep) {
    const QString asked = query.simplified();
    QNetworkReply* reply = nullptr;
    if (engine == QLatin1String("tavily")) {
        QNetworkRequest ask = request(m_endpoints.value(engine));
        ask.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
        ask.setRawHeader("Authorization", "Bearer " + credential.toUtf8());
        reply = m_network.post(ask, QJsonDocument(QJsonObject{{QStringLiteral("query"), asked},
                                                               {QStringLiteral("max_results"), limit}})
                                        .toJson(QJsonDocument::Compact));
    } else if (engine == QLatin1String("brave")) {
        QUrl url = m_endpoints.value(engine);
        url.setQuery(QUrlQuery{{QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(asked))},
                               {QStringLiteral("count"), QString::number(qBound(1, limit, 20))}});
        QNetworkRequest ask = request(url);
        ask.setRawHeader("Accept", "application/json");
        ask.setRawHeader("X-Subscription-Token", credential.toUtf8());
        reply = m_network.get(ask);
    } else if (engine == QLatin1String("searxng")) {
        QUrl url(credential);
        if (!url.isValid() || url.host().isEmpty()
            || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) {
            found({}, tr("The SearXNG address is not valid."));
            return;
        }
        QString path = url.path();
        while (path.endsWith(QLatin1Char('/')))
            path.chop(1);
        url.setPath(path + QStringLiteral("/search"));
        url.setQuery(QUrlQuery{{QStringLiteral("q"), QString::fromLatin1(QUrl::toPercentEncoding(asked))},
                               {QStringLiteral("format"), QStringLiteral("json")}});
        QNetworkRequest ask = request(url);
        ask.setRawHeader("Accept", "application/json");
        reply = m_network.get(ask);
    } else {
        QNetworkRequest ask = request(m_endpoints.value(QStringLiteral("duckduckgo")));
        ask.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/x-www-form-urlencoded"));
        reply = m_network.post(ask, "q=" + QUrl::toPercentEncoding(asked));
    }
    // Una prueba no la corta `cancel`: no es de la conversación.
    if (!keep)
        track(reply);
    const int epoch = m_epoch;
    connect(reply, &QNetworkReply::finished, this, [this, reply, engine, limit, found, epoch, keep] {
        reply->deleteLater();
        if (epoch != m_epoch && !keep)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            found({}, searchProblem(engine, status));
            return;
        }
        const QByteArray body = reply->read(kMaxPage);
        QList<WebResult> results;
        auto add = [&](const QString& title, const QString& address, const QString& snippet) {
            const QUrl url(address);
            if (results.size() < limit && webUrlProblem(url).isEmpty())
                results.append({title.simplified(), url.toString(), snippet.simplified()});
        };
        if (engine == QLatin1String("duckduckgo")) {
            for (const WebResult& result : parseDuckResults(QString::fromUtf8(body), limit))
                add(result.title, result.url, result.snippet);
        } else {
            const QJsonObject json = QJsonDocument::fromJson(body).object();
            // Brave las trae en web.results, con <strong> en el resumen.
            const QJsonArray items = engine == QLatin1String("brave")
                                         ? json[QLatin1String("web")][QLatin1String("results")].toArray()
                                         : json[QLatin1String("results")].toArray();
            for (const QJsonValue& item : items) {
                QString snippet = item[QLatin1String(engine == QLatin1String("brave") ? "description" : "content")].toString();
                if (engine == QLatin1String("brave"))
                    snippet = htmlToText(snippet).text;
                add(htmlToText(item[QLatin1String("title")].toString()).text, item[QLatin1String("url")].toString(),
                    snippet);
            }
        }
        found(results, results.isEmpty() ? tr("The search returned no readable results.") : QString());
    });
}

void WebClient::download(const QString& address, const QString& path) {
    fetch(QUrl(address.trimmed()), 0, kMaxDownload, [this, address, path](const Fetched& got) {
        QString error = got.error;
        if (error.isEmpty() && got.cut)
            error = tr("The file is too large to download.");
        if (error.isEmpty()) {
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(got.body) != got.body.size() || !file.commit())
                error = file.errorString();
        }
        emit downloaded(address, path, error);
    }, true);
}

void WebClient::inspect(const QString& address) {
    // Basta con el principio: lo que importa va en las cabeceras.
    fetch(QUrl(address.trimmed()), 0, 64 * 1024, [this, address](const Fetched& got) {
        WebFile file;
        file.url = got.url.toString();
        file.type = got.contentType;
        file.name = got.fileName.isEmpty() ? got.url.fileName(QUrl::FullyDecoded) : got.fileName;
        file.size = got.cut ? got.length : got.body.size();
        emit inspected(address, file, got.error);
    });
}

}
