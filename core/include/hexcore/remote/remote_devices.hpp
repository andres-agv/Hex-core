#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

namespace hexcore {

// Los aparatos emparejados para usar Hex desde fuera (el móvil), y el
// emparejamiento en sí.
//
// Emparejar: Hex enseña un QR con una clave de un solo uso (`newPairingCode`),
// que caduca a los pocos minutos. El aparato la presenta una vez (`pair`) y
// recibe a cambio su propia clave, que guarda y manda en cada petición. De esa
// clave aquí solo se guarda la huella (SHA-256): quien lea el fichero no puede
// hacerse pasar por el aparato. Quitar un aparato le retira la clave al momento.
//
// Se guarda en un JSON (`open`); sin fichero vive solo en memoria (pruebas).
class RemoteDevices : public QObject {
    Q_OBJECT
public:
    struct Device {
        QString id;
        QString name;
        QDateTime paired;
        QDateTime lastSeen;
        QByteArray keyHash;
    };

    explicit RemoteDevices(QObject* parent = nullptr);

    void open(const QString& file);
    QList<Device> devices() const { return m_devices; }

    // Una clave de emparejamiento nueva; la anterior deja de valer. Caduca a los
    // `ttlSeconds` y sirve una sola vez.
    QString newPairingCode(int ttlSeconds = 600);
    QString pairingCode() const;
    QDateTime pairingExpires() const { return m_codeExpires; }
    // Retira la clave de emparejamiento (al apagar el acceso).
    void dropPairingCode();

    // Empareja un aparato con la clave del QR. Devuelve la clave propia del
    // aparato, o vacío si la del QR no vale (y `error` dice por qué). Tras
    // varios intentos fallidos la clave del QR se retira: hay que generar otra.
    QString pair(const QString& code, const QString& name, QString* error = nullptr);
    // Da de alta un aparato sin clave de emparejamiento: lo que llega de la red
    // de casa o de Tailscale con su interruptor encendido entra sin más.
    QString join(const QString& name);
    // El id del aparato con esa clave, o vacío. Apunta cuándo se le vio.
    QString check(const QString& key);
    bool remove(const QString& id);
    // Los quita todos (la cuenta cambió): a cada uno se le corta lo abierto.
    void clear();

signals:
    void changed();
    void pairingChanged();
    // Se quitó un aparato: hay que cortar lo que tenga abierto.
    void removed(const QString& id);

private:
    void save() const;

    QString m_file;
    QList<Device> m_devices;
    QString m_code;
    QDateTime m_codeExpires;
    int m_failures = 0;
};

}
