#include "hexcore/remote/http_message.hpp"

#include <QUrl>

namespace hexcore {

namespace {

constexpr qsizetype kMaxHead = 16 * 1024;

QByteArray reason(int status) {
    switch (status) {
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    case 503: return "Service Unavailable";
    }
    return "Error";
}

QByteArray commonHeaders() {
    return "Cache-Control: no-store\r\n"
           "X-Content-Type-Options: nosniff\r\n"
           "Referrer-Policy: no-referrer\r\n"
           "X-Frame-Options: DENY\r\n";
}

}

HttpParse parseHttpRequest(QByteArray& buffer, HttpRequest* request, qsizetype maxBody) {
    return parseHttpRequest(buffer, request, [maxBody](const HttpRequest&) { return maxBody; });
}

HttpParse parseHttpRequest(QByteArray& buffer, HttpRequest* request, const HttpBodyLimit& maxBodyFor) {
    const qsizetype end = buffer.indexOf("\r\n\r\n");
    if (end < 0)
        return buffer.size() > kMaxHead ? HttpParse::TooLarge : HttpParse::NeedMore;
    if (end > kMaxHead)
        return HttpParse::TooLarge;
    const QList<QByteArray> lines = buffer.left(end).split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    if (first.size() != 3 || !first.at(2).startsWith("HTTP/1."))
        return HttpParse::Bad;
    HttpRequest r;
    r.method = first.at(0);
    const QByteArray target = first.at(1);
    if (!target.startsWith('/'))
        return HttpParse::Bad;
    const qsizetype mark = target.indexOf('?');
    r.path = QUrl::fromPercentEncoding(mark < 0 ? target : target.left(mark));
    if (mark >= 0)
        r.query = QUrlQuery(QString::fromUtf8(target.mid(mark + 1)));
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        if (line.isEmpty())
            continue;
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0)
            return HttpParse::Bad;
        r.headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    }
    if (r.headers.contains("transfer-encoding"))
        return HttpParse::Bad;
    qsizetype length = 0;
    if (r.headers.contains("content-length")) {
        bool ok = false;
        length = r.headers.value("content-length").toLongLong(&ok);
        if (!ok || length < 0)
            return HttpParse::Bad;
        if (length > maxBodyFor(r))
            return HttpParse::TooLarge;
    }
    const qsizetype bodyStart = end + 4;
    if (buffer.size() - bodyStart < length)
        return HttpParse::NeedMore;
    r.body = buffer.mid(bodyStart, length);
    buffer.remove(0, bodyStart + length);
    *request = std::move(r);
    return HttpParse::Done;
}

QByteArray httpHead(int status, const QByteArray& contentType, qint64 length,
                    const QList<QPair<QByteArray, QByteArray>>& extraHeaders) {
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason(status) + "\r\n";
    if (!contentType.isEmpty())
        out += "Content-Type: " + contentType + "\r\n";
    out += "Content-Length: " + QByteArray::number(length) + "\r\n";
    out += commonHeaders();
    for (const auto& h : extraHeaders)
        out += h.first + ": " + h.second + "\r\n";
    out += "Connection: close\r\n\r\n";
    return out;
}

QByteArray httpResponse(int status, const QByteArray& contentType, const QByteArray& body,
                        const QList<QPair<QByteArray, QByteArray>>& extraHeaders) {
    return httpHead(status, contentType, body.size(), extraHeaders) + body;
}

QByteArray httpEventStreamHead() {
    return "HTTP/1.1 200 OK\r\n"
           "Content-Type: text/event-stream; charset=utf-8\r\n" +
           commonHeaders() + "X-Accel-Buffering: no\r\n"
                             // Sin longitud: el cuerpo acaba cuando se cierra la conexión.
                             "Connection: close\r\n\r\n";
}

QByteArray httpEvent(const QByteArray& name, const QByteArray& data) {
    QByteArray out = "event: " + name + "\n";
    // Cada línea del dato va en su `data:`; el JSON compacto no lleva saltos.
    for (const QByteArray& line : data.split('\n'))
        out += "data: " + line + "\n";
    return out + "\n";
}

}
