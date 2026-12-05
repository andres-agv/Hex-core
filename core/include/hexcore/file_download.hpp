#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QObject>
#include <QString>
#include <QUrl>

#include <memory>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

namespace hexcore {

// Baja un fichero a `target`, pasando por `target.part`, y solo le quita el
// `.part` cuando el tamaño y la huella SHA-256 coinciden con los esperados.
//
// Si el `.part` ya existe, se vuelve a leer para seguir con su huella y se pide
// el resto con Range; si el servidor no hace caso del trozo, se empieza de cero.
// Si el fichero final ya está con el tamaño esperado, se comprueba su huella y
// no se baja nada. Lo bajado se guarda al parar (`stop`) o si se corta la red,
// para seguir luego; se tira si no cuadra con lo esperado.
class FileDownload : public QObject {
    Q_OBJECT
public:
    struct Spec {
        QUrl url;
        QString target;        // ruta final del fichero
        qint64 size = 0;
        QByteArray sha256;     // en hexadecimal, minúsculas
    };
    // «verifying» (leyendo lo que ya había), «downloading», «done», «failed»
    // o «stopped».
    FileDownload(QNetworkAccessManager* network, Spec spec, QObject* parent = nullptr);
    ~FileDownload() override;

    void start();
    // Para y guarda lo bajado.
    void stop();

    const Spec& spec() const { return m_spec; }
    QString state() const { return m_state; }
    qint64 received() const { return m_received; }
    QString error() const { return m_error; }
    // Lo que había ya en disco de este fichero (el final entero o el `.part`).
    static qint64 bytesOnDisk(const Spec& spec);

    // Sin datos durante este tiempo, la descarga se da por cortada.
    static constexpr int kStallMs = 60000;

signals:
    void progress();
    // Acabó: bien (`done`) o mal (`failed`, con `error`).
    void finished(bool ok);

private:
    QString partPath() const { return m_spec.target + QStringLiteral(".part"); }
    void hashExisting(qint64 have, bool complete);
    void request();
    void finish();
    void fail(const QString& error, bool keepPart);
    void close();

    QNetworkAccessManager* m_network;
    Spec m_spec;
    QString m_state = QStringLiteral("stopped");
    qint64 m_received = 0;
    QString m_error;
    std::unique_ptr<QFile> m_file;
    std::unique_ptr<QCryptographicHash> m_hash;
    QNetworkReply* m_reply = nullptr;
    bool m_sawBody = false;
};

}
