#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>
#include <memory>

#include "hexcore/remote/account_gate.hpp"
#include "hexcore/remote/engine_cipher.hpp"
#include "hexcore/remote/peer_policy.hpp"
#include "hexcore/remote/remote_account.hpp"
#include "hexcore/remote/remote_devices.hpp"

class QProcess;
class QTcpServer;
class QTcpSocket;
class QUdpSocket;

namespace hexcore {

// Prestar el motor a otro equipo de casa: el Hex de ese equipo (o de un
// portátil) usa el modelo que corre en la tarjeta de este, y todo lo demás
// (plantilla, herramientas, conversaciones) se queda allí. Ver
// `RuntimeClient::isRemote` para el otro lado.
//
// Escucha en un puerto fijo (`kPort`) y contesta en la red de casa a quien
// pregunta quién presta un motor (`kDiscoveryPort`, por UDP). Emparejar no
// pide QR ni códigos, para que valga en un servidor sin pantalla: se entra con
// la cuenta de este Hex (`setAccount`, la misma que la del móvil). Sin cuenta
// todavía, el primer equipo que llega desde casa la crea; con cuenta, quien
// da usuario y contraseña recibe su clave, que sale en la lista de equipos.
// Sin `setAccount` (pruebas) se entra sin nada.
//
// Todo va cifrado, y quien pide comprueba que habla con este equipo y no con
// otro que conteste en su lugar (`EngineCipher`, con la clave de
// `openIdentity`). Dentro de eso, cada conexión lleva una primera línea JSON
// con lo que pide (`{"hex_engine":1,"op":…}`):
//   pair {device, user, password, create} → {key, name, tailscale}, o un error
//       hex_setup (no hay cuenta: hay que crearla), hex_setup_home (se crea
//       desde casa), hex_bad_user, hex_bad_password, hex_wrong_login, hex_wait
//   models {key}                 → {name, models:[{file, kind, size}]}
//   engine {key, model, ctx, device}
//       lanza `helios_runtime --model <carpeta>/<model> --ctx <ctx>` para esa
//       conexión y a partir de ahí pasa los bytes de un lado a otro sin
//       mirarlos. Antes de que el motor esté listo, lo que dice por stderr va
//       por la conexión como `{"type":"diagnostic","line":…}`. Si no puede,
//       contesta un `error` con código `hex_…` y cierra.
// El modelo se busca por su nombre en la carpeta de los modelos: nunca rutas
// ni opciones del motor que vengan de fuera.
//
// Un equipo a la vez: si otro pide el motor, las conexiones del anterior se
// cortan. Antes del primer motor se le pide sitio a este equipo
// (`setMakeRoom`: soltar su propio modelo).
class EngineServer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY listeningChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY listeningChanged)
    Q_PROPERTY(QString error READ error NOTIFY listeningChanged)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    // El equipo que tiene el motor ahora, o vacío.
    Q_PROPERTY(QString lentTo READ lentTo NOTIFY lendingChanged)
public:
    static constexpr int kPort = 47870;
    static constexpr int kDiscoveryPort = 47871;

    explicit EngineServer(QObject* parent = nullptr);
    ~EngineServer() override;

    // Dónde se guardan los equipos emparejados; vacío, solo en memoria.
    void openDevices(const QString& file);
    // Dónde se guarda la clave con que este equipo demuestra ser él; sin
    // llamarla, una nueva cada vez (pruebas). Perderla obliga a emparejar de nuevo.
    void openIdentity(const QString& file);
    // Su parte pública: la que se queda quien se empareja.
    QByteArray identityKey() const { return m_identity.publicKey; }
    // La cuenta con la que se entra; sin ella, se entra sin nada.
    void setAccount(RemoteAccount* account);
    void setEnabled(bool enabled);
    bool enabled() const { return m_enabled; }
    // El motor y la carpeta de los modelos de este equipo.
    void setRuntime(const QString& path) { m_runtime = path; }
    void setModelsFolder(const QString& folder) { m_modelsFolder = folder; }
    // Los modelos que este equipo tiene elegidos (el de chat y el de imagen),
    // aunque no estén en la carpeta: uno puesto con «Examinar…» también se presta.
    void setChosenModels(const QStringList& paths) { m_chosenModels = paths; }
    // De qué tipo es un modelo («text», «image» o «video»), por el nombre de su fichero.
    void setKindOf(std::function<QString(const QString&)> kindOf) { m_kindOf = std::move(kindOf); }
    // Se le pide sitio a este equipo antes de lanzar el primer motor
    // prestado; `done` cuando lo hay.
    void setMakeRoom(std::function<void(std::function<void()> done)> makeRoom) { m_makeRoom = std::move(makeRoom); }
    // Si este equipo está usando la tarjeta en algo que no se puede cortar (el
    // Estudio generando): entonces no se presta (`hex_busy`).
    void setInUse(std::function<bool()> inUse) { m_inUse = std::move(inUse); }

    // Para pruebas: otro puerto (0, el que dé el sistema; y sin buscar por
    // UDP), argumentos de más para el motor y atender a cualquiera.
    void setPortsForTests(int port, int discoveryPort) { m_port = port; m_discoveryPort = discoveryPort; }
    void setExtraArgumentsForTests(const QStringList& arguments) { m_extraArguments = arguments; }
    void setAnyPeerForTests(bool any) { m_policy.any = any; }
    void setHelloTimeoutForTests(int ms) { m_helloMs = ms; }
    int linksForTests() const { return int(m_links.size()); }
    qsizetype heldForTests() const {
        qsizetype bytes = 0;
        for (const Link& link : m_links)
            bytes += link.buffer.size();
        return bytes;
    }

    bool listening() const;
    int port() const;
    int discoveryPort() const;
    QString error() const { return m_error; }
    QString name() const;
    QVariantList devices() const;
    QString lentTo() const;
    RemoteDevices& pairedDevices() { return m_devices; }

    Q_INVOKABLE void removeDevice(const QString& id);

signals:
    void listeningChanged();
    void devicesChanged();
    void lendingChanged();

private:
    struct Link {
        EngineCipher cipher;
        QByteArray buffer;
        bool hello = false;
        bool tailscale = false;
        bool engine = false;     // pidió el motor (con su clave): lo que mande después es para él
        QString device;          // el id del equipo, ya comprobada su clave
        QProcess* process = nullptr;
        QString trace;           // con HEXCORE_ENGINE_TRACE: dónde se copia lo que va al motor
        bool ready = false;      // el motor ya dijo `ready`: se pasa todo tal cual
        QByteArray out;          // lo que el motor ha dicho antes de `ready`, sin línea entera aún
        QByteArray err;
    };

    void listen();
    void close();
    void accept();
    void readFrom(QTcpSocket* socket);
    void handleHello(QTcpSocket* socket, const QJsonObject& hello);
    void joinDevice(QTcpSocket* socket, const QJsonObject& hello);
    // Lo que se le manda a quien conectó, cifrado.
    void send(QTcpSocket* socket, const QByteArray& data);
    void replyAndClose(QTcpSocket* socket, const QJsonObject& reply);
    void refuse(QTcpSocket* socket, const QString& code, const QString& message = {});
    void lend(QTcpSocket* socket, const QString& model, const QString& context);
    void launch(QTcpSocket* socket, const QString& modelPath, const QString& context);
    void relayOut(QTcpSocket* socket);
    void relayErr(QTcpSocket* socket);
    // Lo que manda el otro equipo, a su motor (y, si se pide, a la traza).
    void toEngine(QTcpSocket* socket, const QByteArray& data);
    void drop(QTcpSocket* socket);
    void dropDevice(const QString& id);
    void answerDiscovery();
    bool anyEngine() const;

    RemoteDevices m_devices;
    EngineCipher::Identity m_identity = EngineCipher::newIdentity();
    // La cuenta y quién puede conectar: lo mismo que en el acceso del móvil.
    // Un equipo tiene la conexión de su motor y, de paso, alguna consulta suelta.
    AccountGate m_gate{&m_devices};
    PeerPolicy m_policy{true, true, false, 8, 32};
    std::unique_ptr<QTcpServer> m_server;
    std::unique_ptr<QUdpSocket> m_discovery;
    QHash<QTcpSocket*, Link> m_links;
    bool m_enabled = false;
    // Lo que se espera a que quien conecta diga quién es.
    int m_helloMs = 30000;
    int m_port = kPort;
    int m_discoveryPort = kDiscoveryPort;
    QString m_error;
    QString m_runtime;
    QString m_modelsFolder;
    QStringList m_chosenModels;
    // Lo que se ofrece: nombre del fichero y su ruta, los de la carpeta primero.
    QList<QPair<QString, QString>> offeredModels() const;
    QStringList m_extraArguments;
    std::function<QString(const QString&)> m_kindOf;
    std::function<void(std::function<void()>)> m_makeRoom;
    std::function<bool()> m_inUse;
};

}
