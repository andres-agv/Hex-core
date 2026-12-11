#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include "hexcore/tool_calls.hpp"

namespace hexcore {

// Lo que anuncia un modelo de imagen (`ready.model.image`).
struct ImageInfo {
    int defaultWidth = 1024;
    int defaultHeight = 1024;
    int sizeMultiple = 16;       // ancho y alto, múltiplos de esto
    qint64 maxPixels = 4194304;
    // Lo más que pinta bien de una vez: más grande, repite el motivo (dos
    // coches, dos galaxias). 0 si el motor no lo dice (`native_pixels`).
    qint64 nativePixels = 0;
    int defaultSteps = 0;
    bool stepsFixed = false;     // los pasos que se pidan se ignoran
    bool references = false;     // admite fotos de referencia (editar)
    bool alpha = false;          // puede hacer imágenes con fondo transparente
};

// Lo que el motor anuncia en `ready` sobre el modelo cargado.
struct ModelInfo {
    // "text" o "image". Un motor anterior a los modelos de imagen no lo dice: es texto.
    QString kind = QStringLiteral("text");
    ImageInfo image;
    QString architecture;
    int maxSeqLen = 0;
    bool multimodal = false;
    bool visionDropped = false;   // el HNF trae visión pero no cupo en esta carga
    int chatTemplateBytes = 0;    // 0: el HNF no trae plantilla
    // Token inicial y final que declara el tokenizer del HNF, para las variables
    // `bos_token` y `eos_token` de la plantilla. Vacíos si no los declara.
    // `announcesTokens` es false con un motor anterior, que no los cuenta.
    bool announcesTokens = false;
    QString bosToken;
    QString eosToken;
    // Las marcas entre las que el modelo escribe su razonamiento, si piensa.
    // Sin marca de cierre, el modelo cargado no piensa (o el motor no lo dice).
    QString thinkOpen;
    QString thinkClose;
    bool thinks() const { return !thinkClose.isEmpty(); }
    // Cómo llama a herramientas. Sin sintaxis (o con una que no se sabe leer),
    // el modelo cargado no llama, o el motor es anterior y no lo dice.
    ToolFormat tools;
};

// Cliente de `helios_runtime`: lanza el proceso y habla con él por NDJSON
// (una petición por línea en stdin, un evento por línea en stdout).
// Contrato: tools/RUNTIME_PROTOCOL.md del motor, protocolo 2.
//
// No formatea prompts ni interpreta el texto: solo transporta.
class RuntimeClient : public QObject {
    Q_OBJECT
public:
    enum class State { Stopped, Starting, Ready, Failed };

    explicit RuntimeClient(QObject* parent = nullptr);
    ~RuntimeClient() override;

    // Lanza el runtime. `ready()` llega cuando el modelo está cargado; `failed()`
    // si el proceso no arranca, muere antes de estar listo o habla otro protocolo.
    void start(const QString& program, const QStringList& arguments);

    State state() const { return m_state; }
    // El proceso del runtime sigue vivo, esté listo o no.
    bool running() const { return m_process.state() != QProcess::NotRunning; }
    const ModelInfo& model() const { return m_model; }

    // Cada petición devuelve el `request_id` que se le asignó, o vacío si el
    // runtime no está listo.
    QString requestChatTemplate();
    // `attachments`: ids devueltos por `sendImage`, en el orden de sus marcadores.
    QString sendTurn(const QJsonArray& messages, const QJsonObject& generation = {},
                     const QString& session = QStringLiteral("0"), const QStringList& attachments = {});
    // Sube una imagen RGB8: `height` filas de `stride` bytes, tres por píxel. El id
    // que devuelve se da después a `sendTurn`; el motor lo consume al usarlo.
    // Con `alpha`, cuatro bytes por píxel (`rgba8`, motor 2026.12.06.3 o más nuevo).
    QString sendImage(const QByteArray& rgb, int width, int height, int stride, bool alpha = false);
    // Pide una imagen a un modelo de imagen: `params` lleva `prompt` y, si se
    // quieren, `width`, `height`, `steps`, `seed` y `attachment_ids`. El resultado
    // llega por `imageReceived`; el progreso, por `imageProgress`.
    QString requestImage(const QJsonObject& params);
    QString cancel(const QString& turnId);
    QString send(QJsonObject request);

    // Pide el cierre ordenado. `stopped()` llega cuando el proceso termina.
    void shutdown();

signals:
    void ready();
    void failed(const QString& reason);
    void stopped();

    void turnStarted(const QString& id);
    void textDelta(const QString& id, const QString& text);
    void turnCompleted(const QString& id, const QJsonObject& event);
    void chatTemplateReceived(const QString& id, const QString& chatTemplate);
    void requestSucceeded(const QString& id, const QJsonObject& event);
    void requestFailed(const QString& id, const QString& code, const QString& message,
                       const QJsonObject& event);
    // Una imagen terminada: la línea `image_result` y sus píxeles RGB8, `stride`
    // bytes por fila.
    void imageReceived(const QString& id, const QJsonObject& event, const QByteArray& rgb);
    // Cómo va una imagen: `phase` es encode, denoise o decode.
    void imageProgress(const QString& id, const QString& phase, int step, int steps);

    // Todo evento tal como llegó, también los que tienen señal propia.
    void eventReceived(const QJsonObject& event);
    // Una línea de stderr del runtime: diagnóstico, no protocolo.
    void diagnostic(const QString& line);

private:
    void readEvents();
    void readDiagnostics();
    void handle(const QJsonObject& event);
    void fail(const QString& reason);

    QProcess m_process;
    QByteArray m_stdout;
    // Los bytes de una imagen que aún faltan por llegar tras su `image_result`,
    // lo recibido y la línea que los anunció.
    qint64 m_binaryLeft = 0;
    QByteArray m_binary;
    QJsonObject m_binaryEvent;
    QByteArray m_stderr;
    // Por qué no pudo cargar el modelo, si el motor lo dijo al arrancar.
    QString m_loadError;
    static bool noRoomOnCard(const QString& error);
    State m_state = State::Stopped;
    ModelInfo m_model;
    quint64 m_nextId = 1;
};

}
