#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrlQuery>

namespace hexcore {

// HTTP/1.1 mínimo para el acceso externo: lo justo para servir la página del
// móvil y su API. Una petición por conexión, cuerpo solo con Content-Length (sin
// `chunked`), cabeceras de hasta 16 KiB.
struct HttpRequest {
    QByteArray method;
    QString path;        // sin la consulta, ya descodificado
    QUrlQuery query;
    QHash<QByteArray, QByteArray> headers;   // nombres en minúsculas
    QByteArray body;

    QByteArray header(const QByteArray& name) const { return headers.value(name.toLower()); }
};

enum class HttpParse { NeedMore, Done, Bad, TooLarge };

// Lee una petición del principio de `buffer`. Con `Done` la quita de él.
// `maxBody`: lo más que se acepta de cuerpo.
HttpParse parseHttpRequest(QByteArray& buffer, HttpRequest* request, qsizetype maxBody);

// Una respuesta entera, con `Connection: close`, sin caché y sin que el
// navegador adivine el tipo.
QByteArray httpResponse(int status, const QByteArray& contentType, const QByteArray& body,
                        const QList<QPair<QByteArray, QByteArray>>& extraHeaders = {});

// El principio de una respuesta que sigue abierta mandando eventos
// (`text/event-stream`), y un evento.
QByteArray httpEventStreamHead();
QByteArray httpEvent(const QByteArray& name, const QByteArray& data);

}
