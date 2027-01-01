#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>
#include <memory>

#include "hexcore/remote/http_message.hpp"
#include "hexcore/remote/account_gate.hpp"
#include "hexcore/remote/peer_policy.hpp"
#include "hexcore/remote/remote_account.hpp"
#include "hexcore/remote/remote_devices.hpp"

class QTcpServer;
class QTcpSocket;
class QTemporaryDir;

namespace hexcore {

class ChatSession;
class ConversationStore;
class Watchers;
struct Notice;

// Usar Hex desde el móvil, por la red de casa o por Tailscale: cada forma de
// llegar tiene su interruptor (`setLanEnabled`, `setTailscaleEnabled`). Con
// alguno encendido, escucha en el puerto `port` y sirve una página (dentro de
// Hex, sin nada de Internet) que habla con la misma `ChatSession` que la
// ventana: lo que se haga en el móvil se ve en el PC y al revés. Con los dos
// apagados no escucha nada.
//
// Solo atiende a quien llega por una forma encendida: direcciones de la red de
// casa (`isLanPeer`) o de Tailscale (`isTailscalePeer`); apagar una corta al
// momento a los que entraron por ella. Sin códigos de emparejar: se entra con
// la cuenta de este Hex (`setAccount`, `RemoteAccount`). Sin cuenta todavía,
// la página ofrece crearla (solo desde casa); con cuenta, pide usuario y
// contraseña una vez y recibe su propia clave, que manda en cada petición y
// sale en la lista de aparatos de Ajustes. Cambiar la contraseña echa a todos.
// Sin `setAccount` (pruebas) se entra sin nada. Cada forma de llegar tiene su
// QR, con su dirección y nada más.
//
// La API, toda en JSON y con `Authorization: Bearer <clave>`:
//   GET  /api/account                   → {exists}: si hay que crearla
//   POST /api/pair {name, user, password, create}
//                                       → {key}, o {error: setup | setup_home |
//                                         user | password | wrong | wait, seconds}
//   GET  /api/events                    eventos: snapshot, state, message,
//                                       messages, conversations
//   POST /api/send {text, images:[b64]} POST /api/stop  POST /api/new
//   GET  /api/file?row=&i=              → un archivo ofrecido: el documento del
//                                         modelo, o el de la red bajado aquí
//   POST /api/open {id}                 GET  /api/image?row=&i= (o &gen=)
//   POST /api/mode {mode}               "chat" o "agent"
//   POST /api/tools {tools:[id]}        las del agente encendidas
//   POST /api/permission {allow}        contestar al permiso que se espera
//   POST /api/option {key, value}       un ajuste del día a día (`setOptions`)
// El estado (`state` y `snapshot`) lleva además el modo, el catálogo del
// agente, lo encendido, el permiso que se espera y los ajustes (`options`).
// Va sin cifrar: en la red de casa lo puede leer quien esté en ella. Por
// Tailscale lo cifra Tailscale.
class RemoteServer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool lanEnabled READ lanEnabled NOTIFY listeningChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY listeningChanged)
    Q_PROPERTY(int port READ port NOTIFY listeningChanged)
    Q_PROPERTY(QString error READ error NOTIFY listeningChanged)
    Q_PROPERTY(QStringList addresses READ addresses NOTIFY addressesChanged)
    Q_PROPERTY(QString address READ address NOTIFY addressesChanged)
    // La dirección de la página, y la misma con la clave de emparejar (vacía
    // si no hay una vigente: usada o caducada).
    Q_PROPERTY(QString baseUrl READ baseUrl NOTIFY pairingChanged)
    Q_PROPERTY(QString qrPath READ qrPath NOTIFY pairingChanged)
    Q_PROPERTY(int qrSize READ qrSize NOTIFY pairingChanged)
    // Lo mismo por Tailscale: la dirección de este equipo allí (vacía si no
    // está conectado) y su QR.
    Q_PROPERTY(bool tailscaleEnabled READ tailscaleEnabled NOTIFY listeningChanged)
    Q_PROPERTY(QString tailscaleAddress READ tailscaleAddress NOTIFY addressesChanged)
    Q_PROPERTY(QString tailscaleUrl READ tailscaleUrl NOTIFY pairingChanged)
    Q_PROPERTY(QString tailscaleQrPath READ tailscaleQrPath NOTIFY pairingChanged)
    Q_PROPERTY(int tailscaleQrSize READ tailscaleQrSize NOTIFY pairingChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(hexcore::RemoteAccount* account READ account CONSTANT)
public:
    static constexpr int kDefaultPort = 47860;

    RemoteServer(ChatSession* chat, ConversationStore* store, QObject* parent = nullptr);
    ~RemoteServer() override;

    // Dónde se guardan los aparatos emparejados; vacío, solo en memoria.
    void openDevices(const QString& file);
    RemoteDevices& pairedDevices() { return m_devices; }

    // El interruptor de la red local. Encenderlo escucha y genera un QR;
    // apagarlo cierra todo lo que haya abierto por ahí.
    void setLanEnabled(bool enabled);
    bool lanEnabled() const { return m_policy.lan; }
    // El interruptor de Tailscale: atiende a los aparatos de su red.
    void setTailscaleEnabled(bool enabled);
    bool tailscaleEnabled() const { return m_policy.tailscale; }
    // El puerto que se intenta primero; si está ocupado, los nueve siguientes.
    void setPreferredPort(int port) { m_preferredPort = port; }
    // Con lo que se le pide al modelo desde el móvil: la web (si la persona la
    // tiene puesta en Ajustes) y el idioma de la página.
    void setWebAllowed(bool allowed) { m_webAllowed = allowed; }
    void setLanguage(const QString& language) { m_language = language; }
    // Solo para pruebas: atender también a quien no es de la red de casa.
    void setMaxUnsentForTests(qint64 bytes) { m_maxUnsent = bytes; }
    int streamsForTests() const;
    void setAnyPeerForTests(bool any) { m_policy.any = any; }
    // Los ajustes del día a día que se ven y se cambian desde el móvil (modelo,
    // razonamiento, web, tema): los da y los aplica quien monta la aplicación,
    // que es quien tiene los ajustes y la carpeta de modelos. `set` dice si lo
    // aplicó. Cuando cambien por otro lado, `optionsChanged`.
    using OptionsGetter = std::function<QJsonObject()>;
    using OptionSetter = std::function<bool(const QString& key, const QJsonValue& value)>;
    void setOptions(OptionsGetter get, OptionSetter set);
    Q_INVOKABLE void optionsChanged();
    // Lo que el agente dejó vigilando: se ve, se para, se reactiva y se borra.
    void setWatchers(Watchers* watchers);
    // Un aviso (notices.hpp) a las páginas abiertas, como evento `notice`.
    void notify(const hexcore::Notice& notice);
    // La cuenta con la que se entra; sin ella, se entra sin nada.
    void setAccount(RemoteAccount* account);
    RemoteAccount* account() const { return m_gate.account(); }

    bool listening() const;
    int port() const;
    QString error() const { return m_error; }
    QStringList addresses() const { return m_addresses; }
    QString address() const { return m_address; }
    QString baseUrl() const;
    QString tailscaleAddress() const { return m_tailscaleAddress; }
    QString tailscaleUrl() const;
    QString tailscaleQrPath() const { return m_tailscaleQrPath; }
    int tailscaleQrSize() const { return m_tailscaleQrSize; }
    QString qrPath() const { return m_qrPath; }
    int qrSize() const { return m_qrSize; }
    QVariantList devices() const;

    Q_INVOKABLE void setAddress(const QString& address);
    Q_INVOKABLE void refreshAddresses();
    Q_INVOKABLE void removeDevice(const QString& id);

signals:
    void listeningChanged();
    void addressesChanged();
    void pairingChanged();
    void devicesChanged();
    // Alguien acaba de hacer algo desde el móvil.
    void used();

private:
    struct Client {
        QByteArray buffer;
        QString device;     // con qué aparato se identificó
        bool stream = false;
        bool patches = false;     // entiende los eventos `patch` (una página de antes, no)
        bool waiting = false;     // espera a que este equipo baje un archivo
        bool tailscale = false;   // llegó por Tailscale, no por la red de casa
    };

    // remote_server.cpp: escuchar, las conexiones y a quién se atiende.
    void applySwitches();
    void listen();
    void close();
    void accept();
    void readFrom(QTcpSocket* socket);
    void route(QTcpSocket* socket, const HttpRequest& request);
    QString deviceOf(const HttpRequest& request);
    // `patch`: lo mismo para quien entiende los cambios sueltos.
    void toStreams(const QByteArray& bytes, const QByteArray& patch = {});
    static QString downloadsFolder();
    void reply(QTcpSocket* socket, int status, const QByteArray& type, const QByteArray& body);
    void replyJson(QTcpSocket* socket, int status, const QJsonObject& body);
    void dropDevice(const QString& id);
    void updateQr();
    // remote_api.cpp: lo que se le cuenta al móvil y lo que pide.
    void watchChat();
    void openStream(QTcpSocket* socket, bool patches);
    void sendRow(int row);
    void broadcast(const QByteArray& name, const QJsonObject& data);
    void flush();
    QJsonObject stateJson() const;
    QJsonObject messageJson(int row) const;
    QJsonArray messagesJson() const;
    QJsonObject conversationsJson() const;
    void handlePair(QTcpSocket* socket, const HttpRequest& request);
    // remote_options.cpp: el modo agente y los ajustes desde el móvil.
    QJsonObject agentJson() const;
    bool routeOptions(QTcpSocket* socket, const QString& path, const HttpRequest& request);
    // remote_desk.cpp: la mesa de trabajo del chat desde el móvil.
    void watchDesk();
    QJsonArray deskJson() const;
    // Cuál es un fichero del ordenador, sin decir dónde está: el mismo en la mesa y en su ficha.
    static QString fileId(const QString& path);
    bool routeDesk(QTcpSocket* socket, const QString& path, const HttpRequest& request);
    // remote_watchers.cpp: los observadores desde el móvil.
    QJsonObject watchersJson() const;
    bool routeWatchers(QTcpSocket* socket, const QString& path, const HttpRequest& request);
    // remote_conversations.cpp: anclar, renombrar y eliminar conversaciones.
    bool routeConversation(QTcpSocket* socket, const QString& path, const HttpRequest& request);
    void handleSend(QTcpSocket* socket, const HttpRequest& request);
    void handleImage(QTcpSocket* socket, const HttpRequest& request);
    void handleFile(QTcpSocket* socket, const HttpRequest& request);
    void sendFile(QTcpSocket* socket, const QString& path);

    ChatSession* m_chat;
    ConversationStore* m_store;
    RemoteDevices m_devices;
    // La cuenta y quién puede conectar: lo mismo que en el motor prestado.
    AccountGate m_gate{&m_devices};
    PeerPolicy m_policy{false, false};
    OptionsGetter m_getOptions;
    OptionSetter m_setOption;
    QPointer<Watchers> m_watchers;
    std::unique_ptr<QTcpServer> m_server;
    QHash<QTcpSocket*, Client> m_clients;
    QString m_tailscaleAddress;
    QString m_tailscaleQrPath;
    int m_tailscaleQrSize = 0;
    bool m_webAllowed = false;
    QString m_language;
    int m_preferredPort = kDefaultPort;
    QString m_error;
    QStringList m_addresses;
    QString m_address;
    QString m_qrPath;
    int m_qrSize = 0;
    // Lo que ha cambiado en la conversación y aún no se ha mandado: se junta
    // un momento para no mandar un evento por token.
    QTimer m_flush;
    QTimer m_heartbeat;
    QSet<int> m_dirtyRows;
    QList<QJsonObject> m_sent;   // cada mensaje como lo tienen los móviles que escuchan
    bool m_dirtyAll = false;
    bool m_dirtyState = false;
    bool m_dirtyConversations = false;
    // Donde se dejan las fotos que llegan del móvil hasta que el almacén las copia.
    std::unique_ptr<QTemporaryDir> m_uploads;
    // Las carpetas de lo bajado de la red para el móvil: se borran al cerrar.
    QSet<QString> m_downloads;
    // Lo más que se le guarda a un móvil que no lee (suspendido, con la
    // conexión abierta): pasado esto se le corta, y al volver pide el estado entero.
    qint64 m_maxUnsent = 8 * 1024 * 1024;
};

}
