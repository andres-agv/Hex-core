#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

namespace testing {

// Un servidor de ficheros de mentira en este equipo, que entiende «Range» como
// Hugging Face. `ignoreRange`: contesta siempre entero. `cutAt`: corta la
// conexión tras mandar esos bytes del cuerpo. `holdAt`: manda esos bytes y se
// queda con el resto hasta `release()`, para que algo pase a media descarga.
class FileServer : public QTcpServer {
public:
    QHash<QByteArray, QByteArray> files;
    QList<QByteArray> requests;
    bool ignoreRange = false;
    qint64 cutAt = -1;
    qint64 holdAt = -1;
    int held() const { return int(m_held.size()); }
    void release() {
        for (const auto& [socket, rest] : std::as_const(m_held)) {
            if (!socket)
                continue;
            socket->write(rest);
            socket->disconnectFromHost();
        }
        m_held.clear();
    }

    FileServer() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                QByteArray data = socket->property("data").toByteArray() + socket->readAll();
                socket->setProperty("data", data);
                if (!data.contains("\r\n\r\n"))
                    return;
                requests.append(data);
                const QByteArray path = data.split(' ').value(1);
                if (!files.contains(path)) {
                    socket->write("HTTP/1.1 404 X\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                const QByteArray body = files.value(path);
                qint64 from = 0;
                const qsizetype at = data.toLower().indexOf("range: bytes=");
                if (at >= 0 && !ignoreRange)
                    from = data.mid(at + 13, data.indexOf('-', at + 13) - at - 13).toLongLong();
                QByteArray head;
                if (from >= body.size() && from > 0) {
                    socket->write("HTTP/1.1 416 X\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                QByteArray part = body.mid(from);
                if (from > 0)
                    head = "HTTP/1.1 206 X\r\nContent-Range: bytes " + QByteArray::number(from) + '-' +
                           QByteArray::number(body.size() - 1) + '/' + QByteArray::number(body.size()) + "\r\n";
                else
                    head = "HTTP/1.1 200 X\r\n";
                head += "Content-Type: application/octet-stream\r\nContent-Length: " + QByteArray::number(part.size()) +
                        "\r\nConnection: close\r\n\r\n";
                if (cutAt >= 0)
                    part = part.left(cutAt);
                if (holdAt >= 0 && part.size() > holdAt) {
                    socket->write(head + part.left(holdAt));
                    m_held.append({socket, part.mid(holdAt)});
                    return;
                }
                socket->write(head + part);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        });
    }
    QString url(const QString& path) const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(serverPort()).arg(path);
    }

private:
    QList<QPair<QPointer<QTcpSocket>, QByteArray>> m_held;
};

}
