#include "hexcore/web_client.hpp"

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

#include <memory>

#include "hexcore/document.hpp"

namespace hexcore {

namespace {
const char kUserAgent[] = "Mozilla/5.0 (compatible; Hex-core/" HEXCORE_VERSION "; public-web-reader)";
const int kTimeoutMs = 12000;
const int kMaxRedirects = 6;
// De una página no se baja más que esto; lo que pase se recorta.
const qint64 kMaxPage = 8 * 1024 * 1024;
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

WebClient::WebClient(QObject* parent)
    : WebSource(parent),
      m_duck(QStringLiteral("https://html.duckduckgo.com/html/")),
      m_tavily(QStringLiteral("https://api.tavily.com/search")),
      m_urlProblem(webUrlProblem),
      m_publicAddress(isPublicAddress) {}

void WebClient::setChecksForTests(std::function<QString(const QUrl&)> urlProblem,
                                  std::function<bool(const QHostAddress&)> publicAddress) {
    m_urlProblem = std::move(urlProblem);
    m_publicAddress = std::move(publicAddress);
}

void WebClient::setSearchEndpoints(const QUrl& duck, const QUrl& tavily) {
    m_duck = duck;
    m_tavily = tavily;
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
    QHostInfo::lookupHost(url.host(), this, [this, url, hop, limit, done, epoch, keep](const QHostInfo& host) {
        if (epoch != m_epoch && !keep)
            return;
        Fetched out;
        out.url = url;
        if (host.error() != QHostInfo::NoError || host.addresses().isEmpty()) {
            out.error = tr("Could not find the site %1.").arg(url.host());
            done(out);
            return;
        }
        for (const QHostAddress& address : host.addresses()) {
            if (!m_publicAddress(address)) {
                out.error = tr("Addresses on this computer or on the home network are not read.");
                done(out);
                return;
            }
        }
        QNetworkRequest ask = request(url);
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
    fetch(QUrl(address.trimmed()), 0, kMaxPage, [this, address, maxChars](const Fetched& got) {
        WebPage page;
        page.url = got.url.toString();
        QString error = got.error;
        const QString& type = got.contentType;
        if (!error.isEmpty()) {
            // nada que leer
        } else if (type == QLatin1String("application/pdf") || got.body.startsWith("%PDF-")) {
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

void WebClient::search(const QString& query, int limit) {
    const QString asked = query.simplified();
    const bool tavily = !m_tavilyKey.isEmpty();
    QNetworkRequest ask = request(tavily ? m_tavily : m_duck);
    QByteArray body;
    if (tavily) {
        ask.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
        ask.setRawHeader("Authorization", "Bearer " + m_tavilyKey.toUtf8());
        body = QJsonDocument(QJsonObject{{QStringLiteral("query"), asked}, {QStringLiteral("max_results"), limit}})
                   .toJson(QJsonDocument::Compact);
    } else {
        ask.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/x-www-form-urlencoded"));
        body = "q=" + QUrl::toPercentEncoding(asked);
    }
    QNetworkReply* reply = m_network.post(ask, body);
    track(reply);
    const int epoch = m_epoch;
    connect(reply, &QNetworkReply::finished, this, [this, reply, query, limit, tavily, epoch] {
        reply->deleteLater();
        if (epoch != m_epoch)
            return;
        QList<WebResult> results;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            emit searched(query, {}, tavily && (status == 401 || status == 403)
                                         ? tr("Tavily did not accept the key.")
                                         : tr("The search engine did not answer."));
            return;
        }
        const QByteArray body = reply->read(kMaxPage);
        if (tavily) {
            for (const QJsonValue& item : QJsonDocument::fromJson(body).object()[QLatin1String("results")].toArray()) {
                const QUrl url(item[QLatin1String("url")].toString());
                if (results.size() < limit && webUrlProblem(url).isEmpty())
                    results.append({item[QLatin1String("title")].toString().simplified(), url.toString(),
                                    item[QLatin1String("content")].toString().simplified()});
            }
        } else {
            for (const WebResult& result : parseDuckResults(QString::fromUtf8(body), limit))
                if (webUrlProblem(QUrl(result.url)).isEmpty())
                    results.append(result);
        }
        emit searched(query, results, results.isEmpty() ? tr("The search returned no readable results.") : QString());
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
