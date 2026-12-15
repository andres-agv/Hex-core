#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPair>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>
#include <memory>

class QUdpSocket;

namespace hexcore {

class Settings;

// El lado de este equipo cuando el motor es de otro (`EngineServer`): buscar
// en la red de casa quién presta un motor, emparejarse con él (lo que da se
// guarda en `Settings`) y preguntarle qué modelos tiene. Usar el motor en sí
// es cosa de `RuntimeClient`.
class EngineLink : public QObject {
    Q_OBJECT
    // Los equipos que contestaron a la última búsqueda: {id, name, address,
    // port, account (ya tiene cuenta; si no, hay que crearla)}.
    Q_PROPERTY(QVariantList servers READ servers NOTIFY serversChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY serversChanged)
    Q_PROPERTY(bool pairing READ pairing NOTIFY pairingChanged)
    Q_PROPERTY(QString pairError READ pairError NOTIFY pairingChanged)
    // Los modelos del equipo emparejado: {file, kind, size}.
    Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
    // "idle", "loading", "ok" o "error"; con error, `modelsError` dice por qué.
    Q_PROPERTY(QString modelsState READ modelsState NOTIFY modelsChanged)
    Q_PROPERTY(QString modelsError READ modelsError NOTIFY modelsChanged)
    // Por dónde contestó la última vez: "lan", "tailscale" o vacío.
    Q_PROPERTY(QString via READ via NOTIFY modelsChanged)
    // Tiene motor instalado.
    Q_PROPERTY(bool serverHasEngine READ serverHasEngine NOTIFY modelsChanged)
public:
    explicit EngineLink(Settings* settings, QObject* parent = nullptr);
    ~EngineLink() override;

    QVariantList servers() const { return m_servers; }
    bool searching() const { return m_searchTimer.isActive(); }
    bool pairing() const { return m_pairing; }
    QString pairError() const { return m_pairError; }
    QVariantList models() const { return m_models; }
    QString modelsState() const { return m_modelsState; }
    QString modelsError() const { return m_modelsError; }
    QString via() const { return m_via; }
    bool serverHasEngine() const { return m_hasEngine; }

    // Pregunta en la red de casa quién presta un motor; contestan durante un
    // segundo y medio.
    Q_INVOKABLE void discover();
    // Entra en ese equipo con su cuenta (o la crea, con `create`, si aún no
    // tiene) y, si acepta, queda guardado en los ajustes.
    Q_INVOKABLE void pair(const QString& address, int port, const QString& user = QString(),
                          const QString& password = QString(), bool create = false);
    // Los modelos del equipo emparejado.
    Q_INVOKABLE void refreshModels();

    // Para pruebas: adónde se pregunta en vez de a toda la red.
    void setDiscoveryTargetsForTests(const QList<QPair<QHostAddress, int>>& targets) { m_targets = targets; }
    // Para pruebas: dejar que use el motor de este mismo equipo.
    void setSelfAllowedForTests(bool allowed) { m_selfAllowed = allowed; }

    // Una pregunta de una línea a un `EngineServer`, cifrada: prueba cada
    // dirección («host:puerto») en orden y devuelve la respuesta, la que
    // contestó y la clave pública de ese equipo, o un objeto vacío si ninguna.
    // `serverKey` es la clave que se le exige; vacía (emparejar), vale la que
    // dé. Si quien contesta es otro equipo, la respuesta es `hex_identity`.
    using Answer = std::function<void(const QJsonObject& reply, const QString& host, const QByteArray& serverKey)>;
    void ask(const QStringList& hosts, const QJsonObject& request, const QByteArray& serverKey, Answer answer,
             bool another = false);

signals:
    void serversChanged();
    void pairingChanged();
    void modelsChanged();
    // Emparejado con un equipo (su nombre).
    void paired(const QString& name);

private:
    void readDiscovery();
    QString describe(const QString& code, const QString& message = QString()) const;

    Settings* m_settings;
    std::unique_ptr<QUdpSocket> m_discovery;
    QTimer m_searchTimer;
    QList<QPair<QHostAddress, int>> m_targets;
    bool m_selfAllowed = false;
    QVariantList m_servers;
    bool m_pairing = false;
    QString m_pairError;
    QVariantList m_models;
    QString m_modelsState = QStringLiteral("idle");
    QString m_modelsError;
    QString m_via;
    bool m_hasEngine = false;
    // Cada pregunta por los modelos lleva su número: la respuesta de una
    // anterior (o de otro equipo, si se cambió entretanto) no se apunta.
    int m_modelsTurn = 0;
};

}
