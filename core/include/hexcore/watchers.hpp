#pragma once

// Los observadores: scripts del modo agente que se quedan vigilando (que acabe
// una descarga, que una web siga en pie, cuánto se calienta algo). El registro
// es de Hex y está en disco (`watchers.db`): el modelo puede olvidarse de uno
// con mucho contexto, pero Hex no. Aquí se lanzan, se cortan a su hora, se
// apunta cómo acabó cada uno y se vuelven a arrancar al abrir Hex. Los comandos
// que `run_command` deja en marcha se apuntan también (`adopt`).

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QVariantList>

#include <memory>
#include <optional>
#include <vector>

class QTemporaryDir;

namespace hexcore {

namespace detail {
class WatcherStore;
}

struct Watcher {
    // El número con el que lo nombra el modelo: no cambia ni se reutiliza (el
    // del proceso, sí).
    qint64 id = 0;
    QString name;
    QString purpose;
    QString command;   // lo que la persona aprobó, tal cual
    QString folder;
    qint64 conversation = 0;
    // until_done (hasta que acabe solo), for (unos minutos: lo corta Hex) o
    // always (sin límite, y arranca cada vez que se abre Hex).
    QString mode = QStringLiteral("until_done");
    int minutes = 0;
    QDateTime expires;
    // active, done, failed, expired o stopped. `reason` dice quién o qué lo
    // paró: person, model, closed (se cerró Hex), lost (Hex se cayó y ya no
    // estaba), outside (lo cortó algo de fuera), output (escribía sin parar) o
    // start (no pudo arrancar).
    QString state;
    QString reason;
    qint64 pid = 0;
    // Cuándo empezó ese proceso: un número de proceso se reutiliza, y sin esto
    // se podría parar otro programa.
    qint64 pidStarted = 0;
    QString log;
    int exitCode = -1;
    QDateTime created;
    QDateTime started;
    QDateTime ended;
    // El modelo ya sabe cómo está (se lo dijo una llamada o un mensaje).
    bool told = false;
    // La marca que llevan en el entorno sus procesos: con ella se encuentran
    // aunque Hex se cayera. Una por cada vez que se lanza.
    QString mark;
    // Se le ha pedido que acabe y puede quedar algo suyo vivo: sigue `active` hasta
    // que no quede nada, y entonces pasa a `endState` y `endReason` o se borra. Se
    // guarda antes de tocarlo: si Hex se cae a medias, lo termina al abrirse.
    QString endState;
    QString endReason;
    bool endForget = false;
    // Lo que la persona pidió que el agente haga cuando avise o acabe; vacío,
    // solo se la avisa a ella (ver `WatcherWaker`).
    QString wake;
    // Lo último de lo que avisó (una línea `HEX_EVENT: …` de su salida).
    QString lastEvent;
    QDateTime lastEventAt;

    bool stopping() const { return !endState.isEmpty(); }
    bool active() const { return state == QLatin1String("active"); }
};

class Watchers : public QObject {
    Q_OBJECT
    // Para la ventana y el móvil, del más nuevo al más viejo: los que corren y
    // los que no. Cada uno, como `describe`.
    Q_PROPERTY(QVariantList active READ activeList NOTIFY changed)
    Q_PROPERTY(QVariantList inactive READ inactiveList NOTIFY changed)

public:
    // Cuántos corren a la vez como mucho, y lo más que se le da a uno de una vez.
    static constexpr int kMaxActive = 5;
    static constexpr int kMaxMinutes = 7 * 24 * 60;
    // Cuántos de los que ya no corren se guardan; los más viejos se borran solos
    // (los de siempre, nunca).
    static constexpr int kMaxInactive = 20;

    explicit Watchers(QObject* parent = nullptr);
    // Al cerrar Hex los para todos y espera a que acaben (unos segundos si
    // alguno no hace caso); al volver a abrirlo, `open` sigue con los que toca.
    ~Watchers() override;

    // `watchers.db` y `watchers/` (las salidas) en esa carpeta; vacía, en
    // memoria. Arranca los de siempre y los que aún tienen tiempo. False si no
    // se pudo abrir: entonces se lleva todo en memoria.
    bool open(const QString& dataFolder, QString* error = nullptr);

    QList<Watcher> all() const { return m_all; }
    std::optional<Watcher> find(qint64 id) const;
    int activeCount() const;

    // Si se puede crear: false, con el porqué, si ya hay demasiados o ese mismo corre.
    bool fits(const Watcher& wanted, QString* why) const;
    // Se aprobó como observador (los que vienen de `run_command`, para una vez).
    bool owns(const Watcher& watcher) const;
    // Lo lanza y lo apunta. Usa de `wanted` el nombre, para qué es, el comando,
    // la carpeta, la conversación, el modo y los minutos. Devuelve su número, o
    // 0 con el porqué (en inglés: lo lee el modelo).
    qint64 create(const Watcher& wanted, QString* error);
    // El mismo comando otra vez, con `minutes` nuevos si los hay. Uno `for` que
    // aún corre no se reinicia: se le da ese tiempo desde ahora.
    bool resume(qint64 id, int minutes, QString* error);
    // Empiezan a pararlo y vuelven al momento: sigue activo, con `stopping`,
    // hasta que no quede nada suyo, tampoco lo que cambió de grupo (`setsid`).
    // Entonces se apunta (o se borra) y sale `changed`.
    bool stop(qint64 id, const QString& reason);
    bool remove(qint64 id);
    // Un comando que ya está en marcha (`run_command`).
    qint64 adopt(const Watcher& running);

    // El final de lo que ha escrito.
    QString output(qint64 id, int chars = 6000) const;
    // Cómo está uno, en una línea para el modelo, y con el final de su salida.
    static QString line(const Watcher& watcher, const QString& last = {});
    QString report(qint64 id, int chars) const;
    // Cómo acabó, para la persona y en su idioma.
    static QString ending(const Watcher& watcher);
    // El modelo acaba de ver cómo está.
    void markTold(qint64 id);
    // Lo que se le cuenta al modelo con un mensaje de esa conversación: los que
    // corren y los que cambiaron desde la última vez. Vacío si no hay nada.
    QString note(qint64 conversation);

    QVariantList activeList() const;
    QVariantList inactiveList() const;
    static QVariantMap describe(const Watcher& watcher);

    // Desde la ventana o el móvil: lo hace la persona.
    Q_INVOKABLE bool stopByPerson(double id) { return stop(qint64(id), QStringLiteral("person")); }
    Q_INVOKABLE bool resumeByPerson(double id) { return resume(qint64(id), 0, nullptr); }
    Q_INVOKABLE bool removeByPerson(double id) { return remove(qint64(id)); }

    // Mira ya cómo van (si no, cada segundo mientras corra alguno).
    void refresh();
    // Solo para pruebas: cuánto dura un minuto.
    void setMinuteForTests(int ms) { m_minuteMs = ms; }

signals:
    void changed();
    // Ha avisado (`what` es "event" y `text`, lo que dice) o ha acabado sin que
    // nadie se lo pidiera ("ended"; cómo, en el propio observador).
    void happened(qint64 id, const QString& what, const QString& text);
    // El modelo acaba de leer cómo está.
    void seen(qint64 id);

private:
    struct Ending;
    Watcher* at(qint64 id);
    // Donde deja su código al acabar.
    static QString exitFileOf(const Watcher& watcher);
    // Si queda algo suyo: él, o lo que abrió si a él lo cortaron.
    bool stillRunning(const Watcher& watcher) const;
    // Lo para; cuando no quede nada, queda en ese estado o, con `forget`, se borra.
    void beginStop(Watcher& watcher, const QString& state, const QString& reason, bool forget = false);
    // Lo que `beginStop` dejó apuntado. Con `reopening`, después se mira si tiene
    // que volver a arrancar (`comeBack`).
    void endProcess(const Watcher& watcher, bool reopening);
    // Apunta los que ya han acabado de pararse. True si hubo alguno.
    bool checkEndings();
    void complete(const Ending& ending);
    // Al abrir Hex, con uno del que ya no queda nada vivo: arranca o se queda parado.
    void comeBack(Watcher& watcher);
    // Lanza su comando desde cero; false, con el porqué, si no arrancó.
    bool launch(Watcher& watcher, QString* error);
    // Por valor: suelen venir de los campos que aquí se vacían.
    void finish(Watcher& watcher, QString state, QString reason);
    // Acabó solo: con qué código, si lo dejó escrito.
    void settle(Watcher& watcher, const QString& otherwise);
    void restore();
    void save(const Watcher& watcher);
    // Lo quita de la lista y del disco, con su salida.
    void forget(qint64 id);
    void announce();
    // Los avisos que ha escrito desde la última vez; con `over`, ya no escribirá más.
    QStringList newEvents(const Watcher& watcher, bool over);
    // Acabaron estos: se cuenta, salvo de los que el modelo ya lo sabe.
    void tellEnded(const QList<qint64>& ids);

    std::unique_ptr<detail::WatcherStore> m_store;
    std::unique_ptr<QTemporaryDir> m_temporary;
    QString m_folder;
    QList<Watcher> m_all;   // del más viejo al más nuevo
    QTimer m_timer;
    std::vector<std::unique_ptr<Ending>> m_endings;   // los que se están parando
    QTimer m_endTimer;
    bool m_closing = false;
    int m_minuteMs = 60000;
    QHash<qint64, qint64> m_read;   // hasta dónde se ha leído la salida de cada uno
    QList<qint64> m_over;           // los que han acabado de pararse y aún no se ha contado
};

}
