#pragma once

#include "hexcore/runtime_client.hpp"
#include "hexcore/studio/studio_store.hpp"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace hexcore::studio {

// El Estudio: la cola de imágenes y videos que se piden con el formulario y el
// motor que los hace (su propio `RuntimeClient`). Uno a la vez, en el orden en
// que se pidieron; todo queda en `StudioStore`.
//
// La tarjeta es de uno solo: antes de cargar un modelo la pide (`setTakeCard`),
// y no la suelta (`cardReleased`) hasta acabar la cola. Quién la tiene lo decide
// HexHost, no esta clase: si no se la dan, lo pedido espera (`waitingForCard`)
// hasta `tryAgain`. Con la tarjeta concedida, espera a `cardGranted`, que llega
// cuando quien la usaba ya la ha dejado libre.
//
// Lo que quedó a medias al cerrar Hex sigue en la cola, pero parada (`paused`):
// abrir Hex no pone la tarjeta a trabajar. También se para si el motor se cae.
class Studio : public QObject {
    Q_OBJECT
    // Las peticiones, de la más nueva a la más antigua: `id`, `kind`, `model`
    // (nombre del fichero), `modelPath`, `form` (como `Form::toJson`), `when`
    // (fecha), `period` (`ConversationListModel::Period`) y `results`, cada uno con `id`, `state`, `seed`, `path`, `width`,
    // `height`, `frames`, `fps`, `steps`, `bytes`, `ms` y `error`.
    Q_PROPERTY(QVariantList requests READ requests NOTIFY requestsChanged)
    // Lo que se está haciendo: `request`, `result`, `phase` (card, load, encode,
    // denoise, decode, mux o stop), `step` (el paso en el que va), `steps`,
    // `fraction` (lo hecho de la fase, -1 si no se sabe), `done` (lo hecho de todo,
    // de 0 a 1) y `left` (segundos que faltan, -1 si no se sabe). Vacío si no se
    // hace nada.
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    Q_PROPERTY(int pending READ pending NOTIFY requestsChanged)
    // Tiene la tarjeta (o la ha pedido y se la están dejando).
    Q_PROPERTY(bool working READ working NOTIFY workingChanged)
    Q_PROPERTY(bool waitingForCard READ waitingForCard NOTIFY workingChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY workingChanged)
    // Mirando qué admite un modelo (`learn`), y por qué no se pudo con el último.
    Q_PROPERTY(bool learning READ learning NOTIFY learned)
    Q_PROPERTY(QString learnError READ learnError NOTIFY learned)
    Q_PROPERTY(QString folder READ folder NOTIFY requestsChanged)
    // Por qué no se pudo abrir lo guardado; vacío si está bien.
    Q_PROPERTY(QString storageError READ storageError NOTIFY requestsChanged)
public:
    explicit Studio(QObject* parent = nullptr);

    // Lo guardado en esa carpeta de datos; vacía, solo en memoria.
    bool open(const QString& dataFolder);
    // Con qué motor se generará lo siguiente.
    void setRuntime(const QString& path);
    // Pide la tarjeta: false si ahora no puede ser.
    void setTakeCard(std::function<bool()> take) { m_takeCard = std::move(take); }

    // Si se puede mirar un modelo ahora (`learn`): no mientras otro usa la tarjeta.
    void setMayLook(std::function<bool()> may) { m_mayLook = std::move(may); }

    QVariantList requests() const { return m_requests; }
    QVariantMap current() const { return m_current; }
    int pending() const { return m_pending; }
    bool working() const { return m_phase != Phase::None; }
    bool waitingForCard() const { return m_waiting; }
    bool paused() const { return m_paused; }
    QString folder() const { return m_store.folder(); }
    QString storageError() const { return m_storageError; }
    bool learning() const { return m_scout.running(); }
    QString learnError() const { return m_learnError; }
    RuntimeClient& runtime() { return m_runtime; }

    // Pone una petición en la cola, con `variants` resultados, y devuelve su id;
    // 0 si no vale (`refused` dice por qué). `form`, como `Form::toJson`.
    Q_INVOKABLE qint64 generate(const QString& kind, const QString& model, const QVariantMap& form, int variants = 1);
    // Otra variante de una petición, con otra semilla. Devuelve su id; 0 si no pudo ser.
    Q_INVOKABLE qint64 addVariant(qint64 request);
    // Un resultado que falló o se paró, otra vez a la cola.
    Q_INVOKABLE void retry(qint64 result);
    // Para lo que se está haciendo. Si queda cola, se queda parada: así la
    // tarjeta vuelve al chat; `resume` la sigue.
    Q_INVOKABLE void stop();
    Q_INVOKABLE void resume();
    // Quitan del disco. Lo que se está haciendo no se quita: antes, `stop`.
    Q_INVOKABLE bool removeResult(qint64 result);
    Q_INVOKABLE bool removeRequest(qint64 request);
    // Copia una imagen de partida (ruta o `file:`) y devuelve su nombre para el
    // formulario; vacío si no se puede leer (`refused` lo dice).
    Q_INVOKABLE QString importPicture(const QString& source);
    // La ruta de un fichero del Estudio, por su nombre.
    Q_INVOKABLE QString pathOf(const QString& name) const { return m_store.path(name); }
    // Guarda una copia de un resultado donde diga la persona. Devuelve por qué
    // no se pudo; vacío si está.
    Q_INVOKABLE QString saveCopy(qint64 result, const QUrl& target) const;
    // Las LoRA de esos ficheros (rutas o `file:`), ya emparejadas, como en el
    // formulario: `high`, `low` y `strength`.
    Q_INVOKABLE QVariantList lorasOf(const QStringList& files) const;
    // Abre un momento el modelo para saber qué admite, si no se sabe ya: un modelo
    // de imagen o de video lo dice al arrancar, sin leer sus pesos. Una vez por
    // modelo y motor, y nunca con el motor de otro equipo (echaría a quien lo usa).
    Q_INVOKABLE void learn(const QString& kind, const QString& model);
    // Lo que admite un modelo, para pintar el formulario: lo que anunció la
    // última vez que se cargó. `known` es false si no se ha cargado nunca.
    Q_INVOKABLE QVariantMap capabilities(const QString& kind, const QString& model) const;
    // El tamaño y los fotogramas que saldrían con ese formulario.
    Q_INVOKABLE QVariantMap outcome(const QString& kind, const QString& model, const QVariantMap& form) const;

    // La tarjeta ya está libre para el Estudio.
    void cardGranted();
    // Quien la tenía ha acabado: si algo esperaba, se vuelve a pedir.
    void tryAgain();

signals:
    // Se ha empezado o acabado de mirar qué admite un modelo.
    void learned();
    void requestsChanged();
    void currentChanged();
    void workingChanged();
    // La cola acabó (o se paró) y su motor ya no ocupa nada.
    void cardReleased();
    // Acabó un resultado, bien o mal (`error` vacío, bien).
    void finished(qint64 result, const QString& error);
    // Algo que pidió la persona no se puede hacer, en sus palabras.
    void refused(const QString& why);

private:
    // Esperando a que dejen la tarjeta, cargando, generando o cerrando el motor.
    enum class Phase { None, Card, Loading, Generating, Closing };

    // studio.cpp: la cola.
    void next();
    void setPhase(Phase phase);
    void setWaiting(bool waiting);
    void setPaused(bool paused);
    void reload();
    void report(const QString& phase, int step = 0, int steps = 0, double fraction = -1);
    void settle(Result::State state, const QString& error = {});
    bool remote() const;
    static QString needsPhoto();
    // studio_learn.cpp: qué admite un modelo.
    void connectScout();
    // studio_engine.cpp: el motor.
    void connectEngine();
    void launch();
    void closeEngine();
    void send();
    bool attach(const QString& name, const char* key, QJsonObject* params, QString* why);
    void received(const QString& id, const QJsonObject& event, const QByteArray& bytes);
    void lost();

    StudioStore m_store;
    QString m_storageError;
    RuntimeClient m_runtime;
    QString m_runtimePath;
    QString m_loadedRuntime, m_loadedModel;   // con qué se lanzó el motor en marcha
    std::function<bool()> m_takeCard;
    std::function<bool()> m_mayLook;
    Phase m_phase = Phase::None;
    bool m_waiting = false;
    bool m_paused = false;
    bool m_stopping = false;
    Request m_job;                 // lo que se está haciendo
    Result m_result;
    QString m_requestId;
    QString m_engineError;         // por qué se cayó el motor, si lo dijo
    QTimer m_patience;             // cuánto se espera a que el motor cancele
    QElapsedTimer m_clock;         // desde que empezó a pintar
    QElapsedTimer m_took;          // desde que se le pidió
    QVariantList m_requests;
    double m_done = 0;             // lo hecho de todo; nunca va hacia atrás
    double m_clockFrom = 0;        // por dónde iba al poner `m_clock`
    QVariantMap m_current;
    RuntimeClient m_scout;         // el que mira qué admite un modelo
    QTimer m_scoutLimit;
    QString m_scouted;             // el modelo que mira
    QString m_learnError;
    QStringList m_asked;           // los ya mirados con este motor
    int m_pending = 0;
};

}
