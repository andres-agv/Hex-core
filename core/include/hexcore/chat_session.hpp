#pragma once

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include "hexcore/chat_template.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/memory/memory_hooks.hpp"
#include "hexcore/runtime_client.hpp"
#include "hexcore/web_client.hpp"
#include "hexcore/web_tools.hpp"

namespace hexcore {

// Los mensajes de la conversación, en orden, para que una vista los pinte.
class MessageModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { RoleRole = Qt::UserRole + 1, TextRole, NoteRole, ImagesRole, ThinkingRole, DocumentsRole, ActivityRole, SourcesRole, FilesRole, ActivityKindRole, GeneratedRole, ToolsUsedRole, RememberedRole };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // `images`: rutas de los ficheros de las imágenes adjuntas. `documents`: los
    // documentos adjuntos, cada uno con su nombre (`name`) y si se recortó (`truncated`).
    int append(const QString& role, const QString& text, const QString& note = {},
               const QStringList& images = {}, const QVariantList& documents = {});
    QString text(int row) const;
    void setText(int row, const QString& text);
    // El razonamiento del modelo antes de contestar, aparte de la respuesta.
    void setThinking(int row, const QString& thinking);
    // Lo que se está haciendo antes de contestar («buscando en la web…»), y las
    // fuentes de la web con las que se contestó: cada una con `title`, `url`,
    // `host` y `pdf`.
    // `kind`: con qué se está, para el icono: "web" o "document".
    void setActivity(int row, const QString& activity, const QString& kind = QStringLiteral("web"));
    void setSources(int row, const QVariantList& sources);
    // Los archivos que el modelo le ofrece a la persona con la respuesta: cada
    // uno con `name`, `url`, `host`, `size` (bytes, -1 si no se sabe) y `type`.
    void setFiles(int row, const QVariantList& files);
    // Las herramientas que usó la respuesta: `name`, `count`, `ms`, `failed`.
    void setToolsUsed(int row, const QVariantList& tools);
    // Las imágenes que creó el modelo con esa respuesta: cada una con `url` (del
    // fichero), `path`, `prompt`, `seed`, `width`, `height`, `steps`, `model`,
    // `seconds`, `edited` y `request` (lo que pidió la persona). La que se está
    // creando va al final con `pending`, su tamaño y por qué paso va (`step`, `steps`).
    void setGenerated(int row, const QVariantList& generated);
    // Cómo acabó un mensaje cuando no fue de la forma normal: "cancelled",
    // "max_tokens", "context_full" o el texto de un error.
    void setNote(int row, const QString& note);
    // El id del mensaje en el almacén (0: sin guardar).
    void setStoredId(int row, qint64 id);
    // Marca los mensajes de los que la memoria guardó algo; desmarca el resto.
    void setRemembered(const QSet<qint64>& storedIds);
    void clear();

private:
    struct Message {
        QString role;
        QString text;
        QString note;
        QStringList images;
        QString thinking;
        QVariantList documents;
        QString activity;
        QString activityKind;
        QVariantList sources;
        QVariantList files;
        QVariantList generated;
        QVariantList toolsUsed;
        qint64 storedId = 0;
        bool remembered = false;
    };
    QList<Message> m_messages;
};

// Las conversaciones guardadas, de la más reciente a la más antigua.
class ConversationListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { IdRole = Qt::UserRole + 1, TitleRole, UpdatedRole, SnippetRole };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void reload(const QList<ConversationSummary>& conversations);

private:
    QList<ConversationSummary> m_conversations;
};

// Una conversación con el modelo cargado. Es lo que la interfaz ve del núcleo:
// arranca el motor, manda los mensajes y va publicando la respuesta.
//
// Si el HNF trae plantilla de chat y el motor anuncia los tokens que esa
// plantilla necesita, el prompt lo formatea este cliente con ella: en cada turno se envía la
// conversación entera ya formateada y el motor reutiliza del KV la parte que
// coincide. Si no, se envía solo el mensaje nuevo y formatea el motor.
//
// Un mensaje puede llevar imágenes. El motor las procesa una vez y las conserva
// en el KV; si deja de tenerlas (conversación reabierta, recorte, motor nuevo), el
// turno siguiente se las vuelve a adjuntar todas.
//
// Un mensaje puede llevar también documentos (texto, PDF): se les saca el texto y
// va delante del mensaje, cada uno entre marcas con su nombre. Lo que no quepa en
// medio contexto se recorta y se dice. En pantalla se ve solo el nombre.
//
// Con un modelo que llama a herramientas (lo anuncia el motor) se le ofrece
// siempre `create_document`, para darle a la persona un PDF, un Word o un texto
// que escribe él en Markdown. Con una fuente web (`setWeb`), un mensaje puede
// dejarle además usar la web: `web_search`, `web_read` y `web_download`, y es el
// modelo quien decide si buscar, qué y qué páginas leer, en tantas vueltas como
// necesite (con un tope). Cada vuelta: el modelo escribe sus
// llamadas, se ejecutan, sus resultados van al prompt con la plantilla del modelo
// y él sigue. Lo que viene de la web son datos, y así se le dice; las páginas
// leídas se enseñan a la persona junto a la respuesta y se guardan con ella.
//
// Con un modelo de imagen (`setImageModel`) se le ofrece también `create_image`:
// el modelo de texto escribe el prompt en inglés y Hex lanza aparte el motor con
// el modelo de imagen. Si los dos no caben en la VRAM (`setVramGb`), se cierra el
// de texto, se genera la imagen, se cierra el de imagen y se vuelve a cargar el de
// texto, que sigue el turno. La imagen se enseña con la respuesta y se guarda con
// ella, con el prompt, la semilla y el tamaño; al modelo solo le vuelve un resumen.
//
// Con un almacén (`setStore`) cada mensaje se guarda en disco según ocurre y una
// conversación guardada se puede reabrir y continuar. Sin él no se guarda nada.
class ChatSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString architecture READ architecture NOTIFY modelChanged)
    // El .hnf que se cargó (o se está cargando) con el último arranque.
    Q_PROPERTY(QString modelPath READ modelPath NOTIFY modelChanged)
    Q_PROPERTY(int contextLength READ contextLength NOTIFY modelChanged)
    Q_PROPERTY(bool vision READ vision NOTIFY modelChanged)
    Q_PROPERTY(bool usesModelTemplate READ usesModelTemplate NOTIFY modelChanged)
    Q_PROPERTY(bool canThink READ canThink NOTIFY modelChanged)
    Q_PROPERTY(int thinkingLevel READ thinkingLevel WRITE setThinkingLevel NOTIFY thinkingLevelChanged)
    Q_PROPERTY(int contextUsed READ contextUsed NOTIFY statsChanged)
    Q_PROPERTY(double tokensPerSecond READ tokensPerSecond NOTIFY statsChanged)
    Q_PROPERTY(int trimmedMessages READ trimmedMessages NOTIFY statsChanged)
    Q_PROPERTY(int compactions READ compactions NOTIFY statsChanged)
    Q_PROPERTY(QAbstractItemModel* messages READ messages CONSTANT)
    Q_PROPERTY(bool webAvailable READ webAvailable NOTIFY webChanged)
    Q_PROPERTY(bool persistent READ persistent NOTIFY storeChanged)
    Q_PROPERTY(QAbstractItemModel* conversations READ conversations CONSTANT)
    Q_PROPERTY(qint64 currentConversation READ currentConversation NOTIFY conversationChanged)
    Q_PROPERTY(QString conversationFilter READ conversationFilter WRITE setConversationFilter
                   NOTIFY conversationFilterChanged)
    // El motor se cerró por llevar un rato sin uso: la sesión sigue en Ready y
    // el mensaje siguiente lo vuelve a cargar.
    Q_PROPERTY(bool asleep READ asleep NOTIFY asleepChanged)
public:
    enum class State { Idle, Loading, Ready, Generating, Failed };
    Q_ENUM(State)

    explicit ChatSession(QObject* parent = nullptr);

    State state() const { return m_state; }
    QString error() const { return m_error; }
    QString architecture() const { return m_runtime.model().architecture; }
    QString modelPath() const { return m_modelPath; }
    int contextLength() const { return m_runtime.model().maxSeqLen; }
    bool vision() const { return m_runtime.model().multimodal; }
    // true: formatea este cliente con la plantilla del HNF. false: formatea el motor.
    bool usesModelTemplate() const { return m_useTemplate; }
    // Por qué no se usa la plantilla del modelo, si no se usa. Para diagnóstico.
    QString templateNote() const { return m_templateNote; }
    int contextUsed() const { return m_contextUsed; }
    double tokensPerSecond() const { return m_tokensPerSecond; }
    // Mensajes antiguos que siguen en pantalla pero ya no se envían al modelo:
    // se recortan cuando la conversación no cabe en el contexto.
    int trimmedMessages() const { return m_trimmed; }
    // Cuántas veces se ha recortado esta conversación para que siguiera cabiendo.
    int compactions() const { return m_compactions; }
    // Tokens visibles que se le piden al motor de una vez. Una respuesta más larga
    // se sigue sola, tramo a tramo (ver `continueAnswer`).
    int answerBlockTokens() const { return m_blockTokens; }
    void setAnswerBlockTokens(int tokens) { m_blockTokens = qMax(1, tokens); }
    // Tokens del último turno que el motor no tuvo que volver a procesar.
    int lastPrefillReused() const { return m_lastPrefillReused; }
    MessageModel* messages() { return &m_messages; }
    RuntimeClient& runtime() { return m_runtime; }

    // Dónde se guardan las conversaciones. El almacén es de quien llama y debe
    // vivir más que la sesión. nullptr: no se guarda nada.
    void setStore(ConversationStore* store);
    bool persistent() const { return m_store && m_store->isOpen(); }
    ConversationListModel* conversations() { return &m_conversations; }
    // De dónde se busca y se lee en la web. Es de quien llama y debe vivir más
    // que la sesión. nullptr: no hay web.
    void setWeb(WebSource* web);
    // Se le puede dejar usar la web al modelo: hay fuente web y el modelo cargado
    // llama a herramientas con una sintaxis que este cliente sabe leer.
    bool webAvailable() const { return m_web != nullptr && canUseTools(); }
    bool canUseTools() const { return m_useTemplate && m_runtime.model().tools.usable(); }
    // La conversación guardada que hay en pantalla; 0 si aún no se ha guardado.
    qint64 currentConversation() const { return m_conversation; }

    // La memoria entre conversaciones. Es de quien llama y debe vivir más que la
    // sesión. nullptr (lo de entrada): sin memoria, el prompt es el de siempre.
    void setMemoryHooks(memory::MemoryHooks* hooks) { m_memory = hooks; }
    memory::MemoryHooks* memoryHooks() const { return m_memory; }
    // Lo que se dice al modelo de cómo ser (Configuración › Personalidad): va
    // delante en el mensaje de sistema. Como la memoria, se congela por
    // conversación: un cambio vale desde la conversación siguiente.
    void setPersonality(const QString& text) { m_personality = text; }

    // Turnos de fondo (la memoria): en una sesión auxiliar del motor, para no
    // tocar el KV de la conversación. Solo con el motor listo, sin turno de la
    // persona, sin estar soltado y formateando con la plantilla del modelo.
    // Uno a la vez. Se apartan solos en cuanto la persona escribe, se recarga o
    // se suelta el motor: llega `backgroundFailed` con `yielded` y se puede
    // repetir más tarde. `backgroundAvailable` avisa de cuándo volver a probar.
    bool backgroundReady() const;
    // `messages` como para la plantilla (role y content). Devuelve el id del
    // turno, o vacío si ahora no se puede.
    QString runBackground(const QJsonArray& messages, int maxTokens, int thinkingTokens = 0);

    // El .hnf del modelo de imagen; vacío, sin imágenes. Se carga cuando hace falta.
    void setImageModel(const QString& path);
    QString imageModel() const { return m_imageModelPath; }
    // La VRAM de la gráfica, en GB, para decidir si caben los dos modelos a la vez.
    // 0: no se sabe, y se cambia de uno a otro.
    void setVramGb(double gb) { m_vramGb = gb; }
    // Si hay que cerrar el modelo de texto para crear una imagen.
    bool imageNeedsSwap() const;
    RuntimeClient& imageRuntime() { return m_imageRuntime; }

    // Lanza `runtimePath --model modelPath` más los argumentos extra.
    Q_INVOKABLE void start(const QString& runtimePath, const QString& modelPath,
                           const QStringList& extraArguments = {});
    // Cierra el motor que haya y lanza otro: para cambiar de motor, de modelo o
    // de contexto. La conversación en pantalla se conserva. No hace nada a media
    // respuesta.
    Q_INVOKABLE void restart(const QString& runtimePath, const QString& modelPath,
                             const QStringList& extraArguments = {});
    // Tras cuántos minutos sin uso se cierra el motor para soltar la VRAM y la
    // RAM; 0, nunca. Cuenta desde que la sesión queda lista (al cargar o al
    // acabar una respuesta). La conversación se queda en pantalla y el mensaje
    // siguiente lanza el mismo motor otra vez y se la lleva entera.
    void setUnloadAfter(int minutes) { setUnloadAfterMs(qint64(qMax(0, minutes)) * 60000); }
    // Lo mismo en milisegundos, para las pruebas.
    void setUnloadAfterMs(qint64 ms);
    bool asleep() const { return m_asleep; }
    // El modelo cargado piensa antes de contestar si se le pide: lo anuncia el
    // motor, con las marcas que separan el razonamiento de la respuesta.
    bool canThink() const { return m_useTemplate && m_runtime.model().thinks(); }
    // Cuánto se le deja pensar en los turnos siguientes: 0 nada, 1 poco, 2 medio,
    // 3 mucho. Es un tope de tokens de razonamiento y el esfuerzo que se le pasa a
    // la plantilla.
    int thinkingLevel() const { return m_thinkingLevel; }
    void setThinkingLevel(int level);
    // Temperatura de muestreo de los turnos siguientes; negativa: la del motor.
    double temperature() const { return m_temperature; }
    void setTemperature(double temperature) { m_temperature = temperature; }
    // Envía un mensaje de la persona. No hace nada si el modelo no está libre.
    // `images`: rutas o URL `file:` de las imágenes que acompañan al mensaje;
    // solo si el modelo cargado ve (`vision`). `documents`: lo mismo para los
    // documentos; si alguno no se puede leer, el mensaje no se envía y se dice por qué.
    // `web`: dejar que el modelo busque y lea en la web para contestar (si
    // `webAvailable`); él decide si le hace falta.
    Q_INVOKABLE void send(const QString& text, const QStringList& images = {},
                          const QStringList& documents = {}, bool web = false);
    // Guarda en el disco una fuente de la web (un PDF), donde la persona diga.
    // El resultado llega en `sourceSaved`.
    Q_INVOKABLE void saveSource(const QString& url, const QUrl& target);
    // Un documento que creó el modelo (uno de `files` con `document`): lo escribe
    // donde diga la persona. El resultado llega también en `sourceSaved`, con la
    // `url` del documento.
    Q_INVOKABLE void saveDocument(const QVariantMap& file, const QUrl& target);
    // Lo escribe en una carpeta temporal para verlo. Devuelve la ruta, o vacío.
    Q_INVOKABLE QString previewDocument(const QVariantMap& file);
    // Copia una imagen creada por el modelo donde diga la persona. El resultado
    // llega en `sourceSaved`, con la `url` de la imagen.
    Q_INVOKABLE void saveImage(const QString& url, const QUrl& target);
    // Corta la respuesta en curso; lo ya generado se conserva.
    Q_INVOKABLE void stop();
    // Vacía la conversación y el KV del motor.
    Q_INVOKABLE void newConversation();
    // Pone en pantalla una conversación guardada, para leerla o continuarla.
    // No hace nada mientras el modelo carga o responde.
    Q_INVOKABLE void openConversation(qint64 conversation);
    // Borra del disco una conversación guardada. No se puede deshacer.
    Q_INVOKABLE void deleteConversation(qint64 conversation);
    // Le cambia el título a una conversación guardada; vale también mientras
    // responde. false si no se pudo (título vacío, no existe).
    Q_INVOKABLE bool renameConversation(qint64 conversation, const QString& title);
    // Lo que se busca en las conversaciones guardadas: la lista enseña solo las
    // que lo tienen (ver `ConversationStore::search`). Vacío: todas.
    QString conversationFilter() const { return m_filter; }
    void setConversationFilter(const QString& filter);

signals:
    void stateChanged();
    void modelChanged();
    void statsChanged();
    void storeChanged();
    void conversationChanged();
    void conversationFilterChanged();
    void thinkingLevelChanged();
    void webChanged();
    void asleepChanged();
    void sourceSaved(const QString& url, const QString& path, const QString& error);
    // Se borró una conversación guardada.
    void conversationRemoved(qint64 conversation);
    // Turnos de fondo (ver `runBackground`).
    void backgroundFinished(const QString& id, const QString& answer);
    void backgroundFailed(const QString& id, const QString& reason, bool yielded);
    void backgroundAvailable();

private:
    void setState(State state, const QString& error = {});
    void launch(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments);
    void unload();
    void setAsleep(bool asleep);
    void becomeReady(bool useTemplate, const QString& note);
    void finishTurn(const QString& note, const QString& lastBlock, bool failed);
    void dispatchTurn();
    void dropAttachments();
    bool dropOldest();
    int headroom() const;
    bool continueAnswer(const QString& reason, const QString& visible);
    void clearConversation();
    void reloadConversations();
    void resetEngine();
    void saveTurn(const QString& answer, const QString& note, bool accepted);
    void showAnswer(const QString& raw, bool final);
    void abandonTurn(const QString& why);
    bool takeToolCalls(const QString& reason, const QString& visible);
    void runNextTool();
    void toolFinished(const ToolResult& result);
    int pageRoom() const;
    QStringList modelMarks() const;
    void resetTools();
    QJsonArray closeRound();
    void startImage();
    void launchImage();
    void sendImageRequest();
    QSize lastImageSize() const;
    void imageDone(const QString& id, const QJsonObject& event, const QByteArray& rgb);
    void imageFailed(const QString& why, bool cancelled = false, bool memory = false);
    void finishImage(const ToolResult& result);
    void deliverImage();
    void stopImageRuntime();
    void restoreText();
    QVariantMap generatedLabel(const QJsonObject& image) const;
    QVariantList roundImages(const QJsonArray& rounds) const;

    RuntimeClient m_runtime;
    MessageModel m_messages;
    State m_state = State::Idle;
    QString m_error;

    ChatTemplate m_template;
    bool m_useTemplate = false;
    QString m_templateNote;
    QString m_templateRequest;
    // Lo que se envía al modelo: los turnos terminados que aún caben.
    QJsonArray m_history;
    // Cuando formatea el motor: si su KV contiene exactamente `m_history`. Si no,
    // el turno siguiente lo vacía y le reenvía la conversación entera.
    bool m_synced = true;
    QJsonObject m_pendingUser;   // el mensaje del turno en curso
    int m_trimmed = 0;
    int m_compactions = 0;

    QString m_turnId;
    // Cuántas imágenes de `m_history`, en orden, se da por hecho que el motor
    // tiene en el KV. Si la cuenta falla el motor lo dice y se rehace de cero.
    int m_engineImages = 0;
    bool m_imagesRetried = false;
    // La respuesta en curso, cuando va por tramos: lo dicho en los anteriores,
    // cuántos van y si ya se recortó la conversación para hacerle sitio.
    QString m_answerPrefix;
    int m_blocks = 1;
    int m_blockTokens = 1024;
    double m_temperature = -1;
    int m_thinkingLevel = 0;
    // Del turno en curso: con qué nivel se pidió, si el prompt dejó el
    // pensamiento abierto y lo que el motor lleva generado en este tramo, tal
    // cual llega (razonamiento y marcas incluidos).
    int m_turnLevel = 0;
    bool m_startsOpen = false;
    QString m_rawBlock;
    // Con qué arrancar cuando termine de cerrarse el motor anterior (`restart`).
    bool m_restarting = false;
    QString m_nextRuntime, m_nextModel;
    QStringList m_nextArguments;
    // Con qué se lanzó el motor de ahora, para volver a cargarlo tras soltarlo.
    QString m_runtimePath, m_modelPath;
    QStringList m_arguments;
    // Soltar el modelo sin uso: el reloj, si se está cerrando por eso, si ya
    // está cerrado y si hay un turno esperando a que vuelva a cargarse.
    QTimer m_idleTimer;
    qint64 m_unloadMs = 0;
    bool m_unloading = false;
    bool m_asleep = false;
    bool m_wakeTurn = false;
    bool m_rebuilt = false;
    QStringList m_attachments;   // ids de los adjuntos subidos para el turno en curso
    int m_answerRow = -1;
    bool m_stopRequested = false;
    int m_contextUsed = 0;
    int m_lastPrefillReused = 0;
    double m_tokensPerSecond = 0;

    WebSource* m_web = nullptr;
    WebTools m_tools;
    // Del turno en curso, si se le ofrecen herramientas: las vueltas terminadas,
    // como mensajes para la plantilla (el del modelo con sus `tool_calls` y una
    // respuesta `tool` por llamada) y como se guardan (`toolRounds`); las llamadas
    // de la vuelta en curso con los resultados que ya han llegado; lo que ha
    // razonado en las vueltas anteriores, y las páginas leídas.
    bool m_turnTools = false;
    bool m_turnWeb = false;      // y entre ellas las de la web
    int m_documentFailures = 0;  // intentos de crear un documento que fallaron en este turno
    QJsonArray m_toolMessages;
    QJsonArray m_toolRounds;
    QList<ToolCall> m_calls;
    QList<ToolResult> m_results;
    bool m_runningTools = false;
    int m_toolCallsMade = 0;
    QString m_turnThinking;
    QVariantList m_turnSources;
    QVariantList m_turnFiles;
    // Imágenes. Por dónde va la que se está creando: cerrando el motor de texto,
    // cargando el de imagen, generando, cerrando el de imagen o volviendo a
    // cargar el de texto.
    enum class ImagePhase { None, Parking, Loading, Generating, Closing, Restoring };
    QString m_imageModelPath;
    double m_vramGb = 0;
    RuntimeClient m_imageRuntime;
    bool m_turnImages = false;
    ImagePhase m_imagePhase = ImagePhase::None;
    bool m_imageSwap = false;        // el de texto se cerró para esta imagen
    QElapsedTimer m_toolClock;       // desde que empezó la herramienta en curso
    bool m_imageRetried = false;     // ya se reintentó tras `insufficient_vram`
    double m_imageShrink = 1.0;      // fracción de píxeles, si no cabía más grande
    QSize m_imageSentSize;           // el tamaño pedido al motor la última vez
    ToolCall m_imageCall;
    QJsonObject m_imageParams;       // la petición `image`, sin `type` ni id
    bool m_imageEdit = false;
    QString m_imageAspect;
    bool m_imageTransparent = false;  // se pidió fondo transparente
    QString m_imageResolution;  // vacía: la normal; "low", "high" o "max"
    QString m_imageRequestId;
    ToolResult m_imageResult;        // lo que se le dará al modelo cuando vuelva
    QVariantList m_turnGenerated;
    QVariantMap m_pendingImage;      // la que se está creando, para la vista
    void showGenerated();
    // La última imagen creada en esta conversación: su fichero y con qué se hizo.
    QString m_lastImagePath;
    QJsonObject m_lastImage;
    // Las instrucciones de sistema con las que se formateó el último prompt.
    QString m_lastSystem;
    // La memoria y su bloque, congelado al empezar la conversación (ver MemoryHooks).
    memory::MemoryHooks* m_memory = nullptr;
    QString m_memoryBlock;
    QString m_memoryNote;  // `MemoryHooks::closingNote`, congelada con el bloque
    bool m_memoryFrozen = false;
    QString m_personality;
    QString m_personalityBlock;    // la que vale en esta conversación
    // El turno de fondo en curso y la sesión auxiliar.
    QString m_bgId;
    QString m_bgOpenId;
    bool m_bgSession = false;      // ya se pidió abrirla a este motor
    bool m_bgUnavailable = false;  // este motor no puede abrirla (sin VRAM)
    bool m_bgStartsOpen = false;
    QStringList m_bgCancelled;     // cancelados antes de que el motor los activara
    void dropBackground(bool cancelInEngine);

    ConversationStore* m_store = nullptr;
    ConversationListModel m_conversations;
    QString m_filter;
    qint64 m_conversation = 0;
    qint64 m_userMessage = 0;     // filas del turno en curso en el almacén
    qint64 m_answerMessage = 0;
};

}
