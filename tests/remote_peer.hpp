// Lo común a las pruebas del acceso desde el móvil (test_remote*.cpp): una
// conexión que habla HTTP con el servidor de verdad.
#pragma once

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>

// Una conexión que manda una petición entera y va leyendo lo que vuelve.
class Peer {
public:
    explicit Peer(int port) { m_socket.connectToHost(QHostAddress::LocalHost, quint16(port)); }
    bool send(const QByteArray& method, const QByteArray& path, const QByteArray& key = {},
              const QByteArray& body = {}, const QByteArray& host = "127.0.0.1") {
        if (!m_socket.waitForConnected(3000))
            return false;
        QByteArray head = method + ' ' + path + " HTTP/1.1\r\nHost: " + host + "\r\n";
        if (!key.isEmpty())
            head += "Authorization: Bearer " + key + "\r\n";
        if (!body.isEmpty() || method == "POST")
            head += "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
        m_socket.write(head + "\r\n" + body);
        return m_socket.waitForBytesWritten(3000);
    }
    // Deja de leer, como un móvil suspendido con la conexión abierta.
    void stall() { m_socket.setReadBufferSize(1024); }
    // Manda eso tal cual: una petición a medias, o solo sus cabeceras.
    bool sendRaw(const QByteArray& bytes) {
        if (!m_socket.waitForConnected(3000))
            return false;
        m_socket.write(bytes);
        return m_socket.waitForBytesWritten(3000);
    }
    // Lee hasta que la conexión se cierra o aparece `until`.
    QByteArray read(const QByteArray& until = {}, int ms = 5000) {
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < ms) {
            if (!until.isEmpty() && m_got.contains(until))
                break;
            if (m_socket.state() != QAbstractSocket::ConnectedState && m_socket.bytesAvailable() == 0)
                break;
            if (m_socket.bytesAvailable() > 0 || m_socket.waitForReadyRead(50))
                m_got += m_socket.readAll();
            QCoreApplication::processEvents();
        }
        return m_got;
    }
    // Lo que ha llegado hasta ahora, sin esperar al cierre (para los eventos).
    QByteArray drain() { return read("never", 100); }
    bool closed() const { return m_socket.state() == QAbstractSocket::UnconnectedState; }
    int status() const { return m_got.mid(9, 3).toInt(); }
    QJsonObject json() const {
        return QJsonDocument::fromJson(m_got.mid(m_got.indexOf("\r\n\r\n") + 4)).object();
    }

private:
    QTcpSocket m_socket;
    QByteArray m_got;
};

// Hace la petición y espera la respuesta entera.
inline Peer* ask(int port, const QByteArray& method, const QByteArray& path, const QByteArray& key = {},
          const QByteArray& body = {}, const QByteArray& host = "127.0.0.1") {
    auto* peer = new Peer(port);
    peer->send(method, path, key, body, host);
    peer->read();
    return peer;
}

// El JSON del último evento `name` de un flujo.
inline QJsonObject lastEvent(const QByteArray& stream, const QByteArray& name) {
    const qsizetype at = stream.lastIndexOf("event: " + name + "\n");
    if (at < 0)
        return {};
    const qsizetype data = stream.indexOf("data: ", at);
    const qsizetype end = stream.indexOf('\n', data);
    return QJsonDocument::fromJson(stream.mid(data + 6, end - data - 6)).object();
}
