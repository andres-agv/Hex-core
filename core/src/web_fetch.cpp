#include "hexcore/web_fetch.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>

#include "hexcore/web_address.hpp"

namespace hexcore {

namespace {

const int kMaxHops = 8;
// Sin nada nuevo durante este tiempo, se da por cortado.
const int kStallMs = 60000;

QByteArray userAgent() {
    return QByteArrayLiteral("Hex-core (+https://github.com)");
}

// Por qué no se puede pedir esa dirección, o vacío.
QString refused(const QUrl& url) {
    if (!url.isValid() || !isWebPage(url))
        return QStringLiteral("it is not an http or https address");
    if (isHomeAddress(url))
        return QStringLiteral("it points to this computer or the home network");
    return {};
}

QString fileNameOf(const QNetworkReply* reply) {
    const QString disposition = QString::fromUtf8(reply->rawHeader("Content-Disposition"));
    static const QRegularExpression star(QStringLiteral(R"(filename\*\s*=\s*[^']*''([^;]+))"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = star.match(disposition); m.hasMatch())
        return QUrl::fromPercentEncoding(m.captured(1).trimmed().toUtf8());
    static const QRegularExpression plain(QStringLiteral(R"re(filename\s*=\s*"?([^";]+)"?)re"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = plain.match(disposition); m.hasMatch())
        return m.captured(1).trimmed();
    return {};
}

// Una petición, siguiendo las redirecciones a mano (para mirar cada salto).
// `onBody` recibe cada trozo del cuerpo de la respuesta final; devuelve false
// para cortar. Rellena todo salvo el cuerpo.
WebAnswer request(const QUrl& start, const QList<QPair<QByteArray, QByteArray>>& headers,
                  const std::shared_ptr<std::atomic_bool>& stop,
                  const std::function<bool(QNetworkReply*, const QByteArray&)>& onBody) {
    WebAnswer answer;
    QNetworkAccessManager network;
    network.setCookieJar(nullptr);
    QUrl url = start;
    for (int hop = 0; hop <= kMaxHops; ++hop) {
        if (const QString why = refused(url); !why.isEmpty()) {
            answer.error = QStringLiteral("the address %1 is not allowed: %2").arg(url.toString(), why);
            return answer;
        }
        if (!answer.hops.isEmpty() && url.scheme() == QLatin1String("http") && answer.url.scheme() == QLatin1String("https"))
            answer.downgraded = true;
        answer.url = url;
        answer.hops.append(url.host());
        QNetworkRequest ask(url);
        ask.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        ask.setRawHeader("User-Agent", userAgent());
        for (const auto& header : headers)
            ask.setRawHeader(header.first, header.second);
        QNetworkReply* reply = network.get(ask);
        QEventLoop loop;
        QTimer stall;
        stall.setSingleShot(true);
        stall.setInterval(kStallMs);
        QTimer poll;
        poll.setInterval(200);
        bool timedOut = false;
        bool cut = false;
        bool redirect = false;
        QObject::connect(&stall, &QTimer::timeout, &loop, [&] {
            timedOut = true;
            reply->abort();
        });
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            if (stop && *stop)
                reply->abort();
        });
        QObject::connect(reply, &QNetworkReply::metaDataChanged, &loop, [&] {
            answer.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            redirect = answer.status >= 300 && answer.status < 400 && reply->hasRawHeader("Location");
        });
        QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
            stall.start();
            const QByteArray chunk = reply->readAll();
            if (redirect || cut)
                return;
            if (!onBody(reply, chunk)) {
                cut = true;
                reply->abort();
            }
        });
        QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, [&] { stall.start(); });
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        stall.start();
        poll.start();
        loop.exec();
        answer.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        answer.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString().section(QLatin1Char(';'), 0, 0).trimmed().toLower();
        answer.length = reply->header(QNetworkRequest::ContentLengthHeader).isValid()
                            ? reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() : -1;
        answer.fileName = fileNameOf(reply);
        const QByteArray location = reply->rawHeader("Location");
        const QNetworkReply::NetworkError failure = reply->error();
        const QString failureText = reply->errorString();
        reply->deleteLater();
        if (stop && *stop) {
            answer.error = QStringLiteral("stopped");
            return answer;
        }
        if (timedOut) {
            answer.error = QStringLiteral("nothing arrived for a minute");
            return answer;
        }
        if (redirect) {
            url = url.resolved(QUrl::fromEncoded(location));
            continue;
        }
        if (cut)
            return answer;
        if (failure != QNetworkReply::NoError && answer.status < 400) {
            answer.error = failureText;
            return answer;
        }
        if (answer.status >= 400)
            answer.error = QStringLiteral("the server answered %1").arg(answer.status);
        return answer;
    }
    answer.error = QStringLiteral("too many redirections");
    return answer;
}

}

WebAnswer webGet(const QUrl& url, qint64 maxBytes, const QList<QPair<QByteArray, QByteArray>>& headers,
                 const std::shared_ptr<std::atomic_bool>& stop) {
    QByteArray body;
    WebAnswer answer = request(url, headers, stop, [&](QNetworkReply*, const QByteArray& chunk) {
        body += chunk;
        return body.size() < maxBytes;
    });
    answer.body = body.left(maxBytes);
    return answer;
}

WebSaved webSave(const QUrl& url, const QString& path, qint64 maxBytes,
                 const std::shared_ptr<std::atomic_bool>& stop,
                 const std::function<void(qint64, qint64)>& progress) {
    WebSaved saved;
    saved.path = path;
    const QString part = path + QStringLiteral(".part");
    QFile file(part);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        saved.error = file.errorString();
        return saved;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 total = -1;
    bool tooBig = false;
    bool writeFailed = false;
    const WebAnswer answer = request(url, {}, stop, [&](QNetworkReply* reply, const QByteArray& chunk) {
        if (total < 0 && reply->header(QNetworkRequest::ContentLengthHeader).isValid())
            total = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (saved.size + chunk.size() > maxBytes) {
            tooBig = true;
            return false;
        }
        if (file.write(chunk) != chunk.size()) {
            writeFailed = true;
            return false;
        }
        hash.addData(chunk);
        saved.size += chunk.size();
        if (progress)
            progress(saved.size, total);
        return true;
    });
    file.close();
    saved.url = answer.url;
    saved.stopped = stop && *stop;
    if (tooBig)
        saved.error = QStringLiteral("the file is larger than %1 GB").arg(maxBytes / (1024 * 1024 * 1024));
    else if (writeFailed)
        saved.error = QStringLiteral("it could not be written to disk: %1").arg(file.errorString());
    else if (!answer.error.isEmpty())
        saved.error = answer.error;
    else if (total >= 0 && saved.size != total)
        saved.error = QStringLiteral("the download was cut (%1 of %2 bytes)").arg(saved.size).arg(total);
    if (!saved.error.isEmpty() || saved.stopped) {
        QFile::remove(part);
        return saved;
    }
    QFile::remove(path);
    if (!QFile::rename(part, path)) {
        saved.error = QStringLiteral("it could not be renamed to %1").arg(QDir::toNativeSeparators(path));
        QFile::remove(part);
        return saved;
    }
    saved.sha256 = hash.result().toHex();
    return saved;
}

// ---- GitHub ----

QString gitHubRepo(const QString& text) {
    QString t = text.trimmed();
    static const QRegularExpression bare(QStringLiteral(R"(^([A-Za-z0-9_.\-]+)/([A-Za-z0-9_.\-]+?)(?:\.git)?/?$)"));
    // «dueño/nombre» tal cual, sin sitio delante.
    if (!t.contains(QLatin1String("://")) && !t.contains(QLatin1String("github.com"))) {
        const auto m = bare.match(t);
        return m.hasMatch() ? m.captured(1) + QLatin1Char('/') + m.captured(2) : QString();
    }
    if (!t.contains(QLatin1String("://")))
        t.prepend(QStringLiteral("https://"));
    const QUrl url(t);
    const QString host = url.host().toLower();
    if (host != QLatin1String("github.com") && host != QLatin1String("www.github.com"))
        return {};
    const QStringList parts = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() < 2)
        return {};
    QString name = parts.at(1);
    if (name.endsWith(QLatin1String(".git")))
        name.chop(4);
    static const QRegularExpression piece(QStringLiteral(R"(^[A-Za-z0-9_.\-]+$)"));
    if (!piece.match(parts.at(0)).hasMatch() || !piece.match(name).hasMatch())
        return {};
    return parts.at(0) + QLatin1Char('/') + name;
}

GitHubAssetUrl gitHubAssetUrl(const QUrl& url) {
    GitHubAssetUrl asset;
    if (url.host().toLower() != QLatin1String("github.com"))
        return asset;
    const QStringList parts = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() != 6 || parts.at(2) != QLatin1String("releases") || parts.at(3) != QLatin1String("download"))
        return asset;
    asset.repo = parts.at(0) + QLatin1Char('/') + parts.at(1);
    asset.tag = QUrl::fromPercentEncoding(parts.at(4).toUtf8());
    asset.name = QUrl::fromPercentEncoding(parts.at(5).toUtf8());
    return asset;
}

GitHubRelease parseGitHubRelease(const QJsonObject& json) {
    GitHubRelease release;
    release.tag = json[QLatin1String("tag_name")].toString();
    release.name = json[QLatin1String("name")].toString();
    release.published = json[QLatin1String("published_at")].toString();
    release.prerelease = json[QLatin1String("prerelease")].toBool();
    for (const QJsonValue& value : json[QLatin1String("assets")].toArray()) {
        const QJsonObject a = value.toObject();
        GitHubAsset asset;
        asset.name = a[QLatin1String("name")].toString();
        asset.url = a[QLatin1String("browser_download_url")].toString();
        asset.size = qint64(a[QLatin1String("size")].toDouble());
        asset.downloads = qint64(a[QLatin1String("download_count")].toDouble());
        const QString digest = a[QLatin1String("digest")].toString();
        if (digest.startsWith(QLatin1String("sha256:")))
            asset.sha256 = digest.mid(7).toLower();
        release.assets.append(asset);
    }
    return release;
}

GitHubRepoInfo parseGitHubRepo(const QJsonObject& json) {
    GitHubRepoInfo repo;
    repo.fullName = json[QLatin1String("full_name")].toString();
    repo.description = json[QLatin1String("description")].toString();
    repo.stars = qint64(json[QLatin1String("stargazers_count")].toDouble());
    repo.license = json[QLatin1String("license")].toObject()[QLatin1String("spdx_id")].toString();
    if (repo.license == QLatin1String("NOASSERTION"))
        repo.license = json[QLatin1String("license")].toObject()[QLatin1String("name")].toString();
    repo.homepage = json[QLatin1String("homepage")].toString();
    repo.archived = json[QLatin1String("archived")].toBool();
    repo.pushed = json[QLatin1String("pushed_at")].toString();
    return repo;
}

QJsonObject gitHubApi(const QString& path, QString* error, const std::shared_ptr<std::atomic_bool>& stop) {
    const WebAnswer answer = webGet(QUrl(QStringLiteral("https://api.github.com/") + path), 4 * 1024 * 1024,
                                    {{"Accept", "application/vnd.github+json"}, {"X-GitHub-Api-Version", "2022-11-28"}},
                                    stop);
    if (answer.status == 404) {
        *error = QStringLiteral("GitHub has nothing there (404)");
        return {};
    }
    if (answer.status == 403 || answer.status == 429) {
        *error = QStringLiteral("GitHub refused for now: too many questions in the last hour; try again later");
        return {};
    }
    if (!answer.error.isEmpty()) {
        *error = answer.error;
        return {};
    }
    QJsonParseError parse;
    const QJsonDocument document = QJsonDocument::fromJson(answer.body, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) {
        *error = QStringLiteral("GitHub answered something that is not JSON");
        return {};
    }
    return document.object();
}

}
