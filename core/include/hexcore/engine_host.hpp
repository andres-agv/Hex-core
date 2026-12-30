#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include "hexcore/chat_template.hpp"
#include "hexcore/runtime_client.hpp"

namespace hexcore {

// El motor de texto y su ciclo de vida: lanzarlo, cambiarlo por otro, cerrarlo
// para soltar la memoria y volver a cargarlo, y dejarle sitio a otro modelo.
// Sabe con qué se lanzó, si está dormido y qué plantilla de chat trae el
// modelo. No sabe nada de conversaciones ni de turnos: quien lo usa
// (`ChatSession`) habla con el motor por `client()` y se entera aquí de cuándo
// está listo, de si falló y de si se paró sin que nadie lo pidiera.
//
// Un cierre pedido aquí (`restart`, `unload`, `release`) no es un fallo: ni
// `failed` ni `stopped` salen por él.
class EngineHost : public QObject {
    Q_OBJECT
public:
    explicit EngineHost(QObject* parent = nullptr);

    RuntimeClient& client() { return m_client; }
    const RuntimeClient& client() const { return m_client; }
    const ModelInfo& model() const { return m_client.model(); }
    bool running() const { return m_client.running(); }

    // Con qué se lanzó el motor de ahora (o el último).
    QString runtimePath() const { return m_runtimePath; }
    QString modelPath() const { return m_modelPath; }
    QStringList arguments() const { return m_arguments; }

    // La plantilla de chat del modelo cargado y si vale para formatear aquí
    // (el HNF la trae, el motor anuncia sus tokens y se pudo interpretar). Si
    // no vale, `templateNote` dice por qué. Se sabe desde `ready`.
    const ChatTemplate& chatTemplate() const { return m_template; }
    bool usesTemplate() const { return m_useTemplate; }
    QString templateNote() const { return m_templateNote; }
    // La plantilla conserva lo razonado en los turnos anteriores.
    bool keepsReasoning() const { return m_keepsReasoning; }

    // Cerrado por `unload` (o sin cargar aún, por `park`): `wake` lo carga.
    bool asleep() const { return m_asleep; }
    // Se sabe del modelo lo que anuncia el motor al cargar (contexto, si ve
    // imágenes, la plantilla): desde el primer `ready` tras `launch` o `park`.
    bool known() const { return m_known; }
    // Cerrándose por `unload`; aún no está dormido.
    bool unloading() const { return m_unloading; }

    // Lo deja apuntado sin lanzarlo, dormido: `wake` lo carga cuando haga
    // falta. Quien llama se asegura de que no hay otro en marcha.
    void park(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments);
    // Lanza el motor. Quien llama se asegura de que no hay otro en marcha.
    void launch(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments);
    // Lo lanza otra vez con lo mismo de la última vez.
    void relaunch() { launch(m_runtimePath, m_modelPath, m_arguments); }
    // Lo cambia por otro: si hay uno en marcha se cierra, y el nuevo se lanza
    // cuando haya soltado la memoria.
    void restart(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments);
    // Se puede cerrar para soltar la memoria: está en marcha y no dormido ni
    // cerrándose ya por eso.
    bool canUnload() const { return !m_asleep && !m_unloading && running(); }
    // Lo cierra para soltar la memoria; al pararse queda dormido.
    void unload();
    // Hace falta otra vez: dormido, se lanza ya; cerrándose por `unload`, en
    // cuanto termine de cerrarse. `ready` llega como en cualquier arranque.
    void wake();
    // Lo cierra porque otro modelo necesita su sitio; `released` cuando lo ha
    // dejado (enseguida, si no estaba en marcha). Volver es cosa de `relaunch`.
    void release();

signals:
    // Se va a lanzar un motor: el que llegue empieza vacío.
    void launching();
    // Lo que se sabe del modelo ha cambiado (lo anuncia el motor al cargar, y
    // luego se decide la plantilla).
    void modelChanged();
    // El modelo está cargado y la plantilla decidida.
    void ready();
    // El motor falló sin que se hubiera pedido cerrarlo.
    void failed(const QString& reason);
    // El motor se paró sin que se hubiera pedido cerrarlo.
    void stopped();
    // Dejó el sitio que se le pidió con `release`.
    void released();
    void asleepChanged();

private:
    void settle(bool useTemplate, const QString& note);
    void setAsleep(bool asleep);

    RuntimeClient m_client;
    ChatTemplate m_template;
    bool m_useTemplate = false;
    bool m_keepsReasoning = false;
    QString m_templateNote;
    QString m_templateRequest;
    QString m_runtimePath, m_modelPath;
    QStringList m_arguments;
    // Con qué arrancar cuando termine de cerrarse el motor anterior (`restart`).
    bool m_restarting = false;
    QString m_nextRuntime, m_nextModel;
    QStringList m_nextArguments;
    bool m_unloading = false;
    bool m_asleep = false;
    bool m_known = false;
    // Se pidió `wake` mientras se cerraba por `unload`.
    bool m_wakePending = false;
    // Se está cerrando por `release`.
    bool m_releasing = false;
};

}
