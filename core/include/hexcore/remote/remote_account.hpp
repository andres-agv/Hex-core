#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QString>

namespace hexcore {

// La cuenta de este Hex para entrar desde fuera: el móvil (por casa o por
// Tailscale) y los equipos que usan su motor. Una por Hex, un usuario y una
// contraseña (decisión del 2026-12-13).
//
// Un Hex recién instalado no tiene cuenta. Mientras no la tiene, el primero
// que llega desde la red de casa la crea (`create`): así se configura un
// servidor sin pantalla desde otro equipo. Por Tailscale no se crea: solo se
// entra con una que ya existe.
//
// De la contraseña solo se guarda una derivación PBKDF2-SHA256 con su sal.
// Tras varios intentos fallidos desde una misma dirección, esa dirección
// espera cada vez más (`check` devuelve `Wait`). Cambiar la contraseña o
// borrar la cuenta emite `replaced`: hay que echar a todos los aparatos.
//
// Se guarda en un JSON (`open`); sin fichero vive solo en memoria (pruebas).
class RemoteAccount : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool exists READ exists NOTIFY changed)
    Q_PROPERTY(QString user READ user NOTIFY changed)
public:
    enum class Result { Ok, Wrong, Wait };

    explicit RemoteAccount(QObject* parent = nullptr);

    void open(const QString& file);
    bool exists() const { return !m_hash.isEmpty(); }
    QString user() const { return m_user; }

    // Por qué no vale un usuario o una contraseña nuevos ("user", "password"),
    // o vacío si valen.
    static QString problem(const QString& user, const QString& password);

    // Crea la cuenta si no la hay. Falso si ya la hay o no vale.
    Q_INVOKABLE bool create(const QString& user, const QString& password);
    // Cambia usuario y contraseña (desde los Ajustes de este equipo).
    Q_INVOKABLE bool change(const QString& user, const QString& password);
    // Borra la cuenta: vuelve a quedar sin configurar.
    Q_INVOKABLE void reset();

    // Comprueba usuario y contraseña de quien llega desde `peer`. Con `Wait`,
    // `seconds` dice cuánto le queda por esperar.
    Result check(const QString& user, const QString& password, const QString& peer, int* seconds = nullptr);

    // Para que las pruebas no tarden: menos vueltas de PBKDF2.
    void setIterationsForTests(int iterations) { m_iterations = iterations; }

signals:
    void changed();
    // La contraseña cambió o se borró la cuenta: las claves dadas ya no valen.
    void replaced();

private:
    QByteArray derive(const QString& password, const QByteArray& salt, int iterations) const;
    void store(const QString& user, const QString& password);
    void save() const;

    struct Failures {
        int count = 0;
        QDateTime until;
    };

    QString m_file;
    QString m_user;
    QByteArray m_salt;
    QByteArray m_hash;
    int m_storedIterations = 0;
    int m_iterations = 120000;
    QHash<QString, Failures> m_failures;
};

}
