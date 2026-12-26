#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTcpSocket>
#include <QTimer>

#include <memory>

#include "hexcore/remote/engine_cipher.hpp"
#include "hexcore/tool_calls.hpp"

namespace hexcore {

// La despedida al motor. `immediate`: no espera a acabar el turno en curso (lo
// cancela) ni a atender lo que tenga en cola; sin eso, al cerrar Hex a media
// respuesta el motor seguía generando hasta el final. Hex nunca apaga
// queriendo que algo termine antes. Un motor anterior ignora el campo.
inline constexpr char kEngineBye[] = "{\"type\":\"shutdown\",\"request_id\":\"bye\",\"immediate\":true}\n";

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

    static ImageInfo fromAnnouncement(const QJsonObject& image);
};

// Lo que anuncia un modelo de video (`ready.model.video`). Lo que no diga el
// motor se queda en lo de entrada; lo que diga se acota, que puede venir del
// motor de otro equipo.
struct VideoInfo {
    // Una calidad que el modelo hace bien («480p», «720p»), por sus píxeles. Si
    // el motor no las lista, salen de su tamaño de entrada y de su máximo.
    struct Resolution {
        QString name;
        qint64 pixels = 0;
    };
    int sizeMultiple = 32;       // ancho y alto, múltiplos de esto
    int minSize = 128;           // el lado más corto que admite
    QList<Resolution> resolutions;
    QString defaultResolution;
    int fps = 24;
    // Los fotogramas posibles: de `minFrames` a `maxFrames`, de `frameStep` en
    // `frameStep` (Wan los quiere de la forma 4k+1).
    int minFrames = 1;
    int maxFrames = 1;
    int frameStep = 1;
    int defaultFrames = 1;
    int defaultSteps = 0;
    bool stepsFixed = false;     // los pasos que se pidan se ignoran
    double guidance = 0;         // 0: el modelo no la tiene
    double minGuidance = 0;
    double maxGuidance = 0;
    bool negativePrompt = false;
    bool firstFrame = false;     // puede empezar en una imagen
    bool photoRequired = false;  // solo sabe empezar en una: sin ella no hay video
    bool lastFrame = false;      // puede acabar en otra
    int references = 0;          // cuántas imágenes de referencia más admite
    int maxLoras = 0;            // cuántas LoRA por video; 0, no las admite

    static VideoInfo fromAnnouncement(const QJsonObject& video);
    // Los fotogramas admitidos más cercanos a `seconds` segundos.
    int framesFor(double seconds) const;
    double secondsOf(int frames) const { return fps > 0 ? double(frames) / fps : 0; }
    // La calidad llamada `name`; la de entrada si no la hay.
    Resolution resolution(const QString& name) const;
};

// Lo que el motor anuncia en `ready` sobre el modelo cargado.
struct ModelInfo {
    // "text", "image" o "video". Un motor anterior a los modelos de imagen no lo
    // dice: es texto.
    QString kind = QStringLiteral("text");
    ImageInfo image;
    VideoInfo video;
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
    // Con qué se muestrea un turno que no pide nada (`sampling` de `ready`): lo que
    // recomienda el fabricante, si el HNF lo trae (`from_model`), o lo del motor.
    // En `no_thinking`, lo de los turnos sin razonar. Vacío con un motor anterior.
    QJsonObject sampling;
};

// Cliente de `helios_runtime`: lanza el proceso y habla con él por NDJSON
// (una petición por línea en stdin, un evento por línea en stdout).
// Contrato: tools/RUNTIME_PROTOCOL.md del motor, protocolo 2.
//
// El motor puede estar también en otro equipo (`EngineServer`): con un
// `program` que es una dirección (`remoteAddress`, «hex-engine:192.168.1.5:47870,
// 100.64.0.2:47870») se conecta a ella en vez de lanzar nada, probando cada
// dirección en su orden, y habla el mismo protocolo por la red. Del modelo
// solo manda el nombre del fichero y del contexto lo pedido; el resto de
// argumentos no salen de este equipo. La clave es `setRemoteKey`, y todo va
// cifrado y solo con el equipo emparejado (`setRemoteServerKey`).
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
    // El proceso del runtime sigue vivo (o la conexión abierta), esté listo o no.
    bool running() const;
    // El motor es de otro equipo (o lo será, con este `program`).
    bool remote() const { return m_remote; }
    // «hex-engine:» y las direcciones (host:puerto) a probar en su orden.
    static QString remoteAddress(const QStringList& hostPorts);
    static bool isRemote(const QString& program);
    // La clave con que este equipo se presenta al que le presta el motor.
    static void setRemoteKey(const QString& key);
    static QString remoteKey();
    // La clave pública de ese equipo, la que se quedó al emparejar: quien
    // conteste sin ser él no llega a oír nada. Sin ella no se conecta.
    static void setRemoteServerKey(const QByteArray& key);
    static QByteArray remoteServerKey();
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
    // llega por `imageReceived`; el progreso, por `generationProgress`.
    QString requestImage(const QJsonObject& params);
    // Pide un video a un modelo de video: `params` lleva `prompt` y, si se
    // quieren, `negative_prompt`, `width`, `height`, `frames`, `steps`,
    // `guidance`, `seed`, `first_frame` y `last_frame` (ids de `sendImage`). El
    // fichero ya hecho llega por `videoReceived`; el progreso, por
    // `generationProgress`.
    QString requestVideo(const QJsonObject& params);
    QString cancel(const QString& turnId);
    QString send(QJsonObject request);

    // Pide el cierre ordenado. `stopped()` llega cuando el proceso termina.
    void shutdown();
    // Lo corta sin esperar a que conteste (no responde a nada). `stopped` llega igual.
    void abort();

signals:
    void ready();
    void failed(const QString& reason);
    void stopped();

    void turnStarted(const QString& id);
    // Leyendo el prompt: cuántos tokens lleva de los que no tenía ya.
    void prefillProgress(const QString& id, int processed, int total);
    void textDelta(const QString& id, const QString& text);
    void turnCompleted(const QString& id, const QJsonObject& event);
    void chatTemplateReceived(const QString& id, const QString& chatTemplate);
    void requestSucceeded(const QString& id, const QJsonObject& event);
    void requestFailed(const QString& id, const QString& code, const QString& message,
                       const QJsonObject& event);
    // Una imagen terminada: la línea `image_result` y sus píxeles RGB8, `stride`
    // bytes por fila.
    void imageReceived(const QString& id, const QJsonObject& event, const QByteArray& rgb);
    // Un video terminado: la línea `video_result` y el fichero (MP4) tal cual.
    void videoReceived(const QString& id, const QJsonObject& event, const QByteArray& file);
    // Cómo va una imagen o un video: `phase` es encode, load, denoise, decode o
    // mux; `step`, los pasos acabados, y `fraction`, lo hecho de la fase (0 a 1; -1 si
    // el motor no lo dice).
    void generationProgress(const QString& id, const QString& phase, int step, int steps, double fraction);

    // Todo evento tal como llegó, también los que tienen señal propia.
    void eventReceived(const QJsonObject& event);
    // Una línea de stderr del runtime: diagnóstico, no protocolo.
    void diagnostic(const QString& line);

private:
    void readEvents();
    void binaryDone();
    void readDiagnostics();
    void diagnosticLine(const QByteArray& line);
    void write(const QByteArray& bytes);
    // runtime_client_remote.cpp: el motor de otro equipo.
    void startRemote(const QString& program, const QStringList& arguments);
    void connectNext();
    QByteArray remoteRead();
    void cipherFailed();
    void remoteEnded();
    QString refusal(const QString& code, const QString& message) const;
    void handle(const QJsonObject& event);
    void fail(const QString& reason);

    QProcess m_process;
    // Con el motor en otro equipo, la conexión, las direcciones que quedan por
    // probar y la petición con que se presenta.
    bool m_remote = false;
    std::unique_ptr<QTcpSocket> m_socket;
    QStringList m_hosts;
    QByteArray m_hello;
    EngineCipher m_cipher;
    QTimer m_connectTimer;
    bool m_remoteOpen = false;
    bool m_remoteConnected = false;
    QString m_remoteError;
    QByteArray m_stdout;
    // Los bytes de una imagen o un video que aún faltan por llegar tras su
    // línea de resultado, lo recibido y la línea que los anunció.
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
