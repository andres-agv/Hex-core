#pragma once

#include <QByteArray>
#include <QString>

namespace hexcore {

// El cifrado de la conexión con un motor prestado (`EngineServer`): todo lo
// que va por ella, desde la contraseña al emparejar hasta la conversación,
// viaja cifrado y con comprobación de que nadie lo ha tocado. Solo bytes: no
// sabe de conexiones. Quien la usa le da lo que llega (`feed`) y manda lo que
// ella le devuelve; lo suyo lo pasa antes por `seal`.
//
// El equipo que presta tiene una clave propia, de larga vida (`Identity`). El
// que pide conoce su parte pública desde que se emparejó y la exige en cada
// conexión: quien conteste en su lugar sin la parte secreta no puede leer ni
// una línea, ni decir nada que se dé por bueno. La primera vez (emparejar)
// todavía no la conoce y se queda con la que le den.
//
// Cómo se hablan (X25519, BLAKE2b y el flujo cifrado XChaCha20-Poly1305 de
// libsodium):
//   quien pide   → "HXE1" + su clave de un solo uso (32 bytes)
//   quien presta → su clave pública (32) + otra de un solo uso (32) + la
//                  cabecera de su flujo (24)
//   quien pide   → la cabecera de su flujo (24)
// Las dos claves del flujo, una por sentido, salen de mezclar lo anterior con
// los dos secretos compartidos (uso único con uso único, y uso único con la
// clave de larga vida). Después, tramas: longitud (4 bytes) y cifrado. Robar
// más tarde la clave de larga vida no deja leer lo ya grabado.
class EngineCipher {
public:
    struct Identity {
        QByteArray publicKey;
        QByteArray secretKey;
        bool valid() const { return publicKey.size() == 32 && secretKey.size() == 32; }
    };
    // Una clave nueva.
    static Identity newIdentity();
    // La de ese fichero; si no hay (o no vale), una nueva que queda guardada.
    static Identity identity(const QString& file);

    // Sin papel: no deja pasar nada.
    EngineCipher() = default;
    // Quien pide. `expected` es la clave pública del equipo emparejado; vacía,
    // vale la que den (emparejar).
    static EngineCipher client(const QByteArray& expected = {});
    // Quien presta.
    static EngineCipher server(const Identity& identity);

    // Quien pide: lo primero que manda.
    QByteArray greeting() const;
    // Lo que llega. Deja en `plain` lo ya descifrado y en `reply` lo que hay
    // que mandar de vuelta. Falso: la conexión no vale y hay que cortarla.
    bool feed(const QByteArray& received, QByteArray* plain, QByteArray* reply);
    // Cifra algo para mandar. Antes de tener las claves lo guarda: sale por
    // el `reply` de `feed` en cuanto las hay.
    QByteArray seal(const QByteArray& plain);

    bool ready() const { return m_txReady && m_rxReady; }
    bool failed() const { return m_failed; }
    // Falló porque el otro lado no es el equipo emparejado.
    bool mismatch() const { return m_mismatch; }
    // La clave pública de quien presta (quien pide la sabe tras el saludo).
    QByteArray serverKey() const { return m_serverKey; }

private:
    enum class Role { None, Client, Server };

    bool derive(const QByteArray& clientOnce, const QByteArray& serverOnce, const QByteArray& mixedOnce,
                const QByteArray& mixedIdentity);
    QByteArray frames(const QByteArray& plain);
    bool open(QByteArray* plain);
    bool fail();

    Role m_role = Role::None;
    bool m_failed = false;
    bool m_mismatch = false;
    bool m_txReady = false;
    bool m_rxReady = false;
    Identity m_identity;        // quien presta: la suya
    QByteArray m_expected;      // quien pide: la que exige
    QByteArray m_serverKey;
    QByteArray m_oncePublic;    // la clave de un solo uso de este lado
    QByteArray m_onceSecret;
    QByteArray m_txKey;
    QByteArray m_rxKey;
    QByteArray m_tx;            // el estado de cada flujo
    QByteArray m_rx;
    QByteArray m_in;            // recibido y aún sin trama entera
    QByteArray m_waiting;       // pasado por `seal` antes de tener las claves
};

}
