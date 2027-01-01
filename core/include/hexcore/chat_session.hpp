#pragma once

#include <QElapsedTimer>
#include <optional>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "hexcore/agent_profile.hpp"
#include "hexcore/agent_toolset.hpp"
#include "hexcore/background_turns.hpp"
#include "hexcore/chat_template.hpp"
#include "hexcore/chat_tool.hpp"
#include "hexcore/chat_event.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/desk.hpp"
#include "hexcore/engine_host.hpp"
#include "hexcore/image_maker.hpp"
#include "hexcore/memory/memory_hooks.hpp"
#include "hexcore/message_model.hpp"
#include "hexcore/runtime_client.hpp"
#include "hexcore/turn_state.hpp"
#include "hexcore/web_client.hpp"
#include "hexcore/weather_tool.hpp"
#include "hexcore/web_tools.hpp"

namespace hexcore {

namespace detail {
class AgentDesk;
class DeskTool;
class DocumentReader;
class PlanTool;
class CardTurn;
}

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
// Cada conversación tiene su mesa de trabajo (`desk`, desk.hpp): los ficheros con los
// que se trabaja. El modelo recibe su índice, la lee y la cambia por tramos
// (`desk_read`, `desk_edit`) y, para una tarea de varios pasos, tiene el plan
// (`update_plan`). En el agente, además, agent_desk.hpp.
//
// Con un almacén (`setStore`) cada mensaje se guarda en disco según ocurre y una
// conversación guardada se puede reabrir y continuar. Sin él no se guarda nada.
class ChatSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    // Hay un mensaje enviado que espera a que el motor vuelva a cargarse (se
    // había soltado por falta de uso). El estado es `Loading`, pero es un
    // turno en marcha: se puede parar, y la pantalla enseña Parar.
    Q_PROPERTY(bool waiting READ waiting NOTIFY waitingChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString architecture READ architecture NOTIFY modelChanged)
    // El .hnf que se cargó (o se está cargando) con el último arranque.
    Q_PROPERTY(QString modelPath READ modelPath NOTIFY modelChanged)
    Q_PROPERTY(int contextLength READ contextLength NOTIFY modelChanged)
    Q_PROPERTY(bool vision READ vision NOTIFY modelChanged)
    // false: el modelo de chat no sirve para pedirle imágenes (el catálogo lo
    // marca) y no se le ofrece crearlas, aunque haya modelo de imagen.
    Q_PROPERTY(bool imageChat READ imageChat NOTIFY imageChatChanged)
    // El modelo de imagen está trabajando (cargando, creando o cerrándose).
    Q_PROPERTY(bool imageWorking READ imageWorking NOTIFY imageWorkingChanged)
    Q_PROPERTY(bool usesModelTemplate READ usesModelTemplate NOTIFY modelChanged)
    // false: el modelo cargado no puede usar herramientas, así que no ve la mesa.
    Q_PROPERTY(bool seesDesk READ seesDesk NOTIFY modelChanged)
    Q_PROPERTY(bool canThink READ canThink NOTIFY modelChanged)
    // El muestreo por defecto del modelo cargado (`ModelInfo::sampling`).
    Q_PROPERTY(QVariantMap modelSampling READ modelSampling NOTIFY modelChanged)
    Q_PROPERTY(int thinkingLevel READ thinkingLevel WRITE setThinkingLevel NOTIFY thinkingLevelChanged)
    Q_PROPERTY(int contextUsed READ contextUsed NOTIFY statsChanged)
    Q_PROPERTY(double tokensPerSecond READ tokensPerSecond NOTIFY statsChanged)
    Q_PROPERTY(int trimmedMessages READ trimmedMessages NOTIFY statsChanged)
    Q_PROPERTY(int compactions READ compactions NOTIFY statsChanged)
    // El modelo sigue con un resumen de los mensajes que ya no se le mandan.
    Q_PROPERTY(bool summarized READ summarized NOTIFY statsChanged)
    Q_PROPERTY(QAbstractItemModel* messages READ messages CONSTANT)
    Q_PROPERTY(bool webAvailable READ webAvailable NOTIFY webChanged)
    Q_PROPERTY(bool persistent READ persistent NOTIFY storeChanged)
    // Por qué no se pudo guardar el último mensaje o su respuesta (el disco
    // lleno, el fichero bloqueado); vacío si se guardan. Se conversa igual, y
    // la pantalla lo dice. Se va cuando un mensaje vuelve a guardarse.
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveErrorChanged)
    Q_PROPERTY(QAbstractItemModel* conversations READ conversations CONSTANT)
    Q_PROPERTY(qint64 currentConversation READ currentConversation NOTIFY conversationChanged)
    Q_PROPERTY(QString conversationFilter READ conversationFilter WRITE setConversationFilter
                   NOTIFY conversationFilterChanged)
    // El modo de lo que hay en pantalla: "chat" o "agent". Cada conversación
    // es de uno y la lista enseña solo las del modo en curso. Cambiarlo deja
    // la pantalla sin conversación; no se puede a media respuesta.
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    // El catálogo del modo agente: de cada herramienta, `id`, `title`,
    // `summary`, `changes`, `within` e `icon` (ver ToolInfo).
    Q_PROPERTY(QVariantList agentCatalog READ agentCatalog NOTIFY agentCatalogChanged)
    // Las que la persona tiene encendidas (sus `id`): valen para todas las
    // conversaciones de agente, y la aplicación las guarda en los ajustes.
    Q_PROPERTY(QStringList agentTools READ agentTools WRITE setAgentTools NOTIFY agentToolsChanged)
    // El perfil de agente del modelo cargado (agent_profile.hpp), con las claves
    // del bloque del catálogo: el que vale (catálogo y lo cambiado aquí) y el del
    // catálogo solo.
    Q_PROPERTY(QVariantMap agentProfile READ agentProfileMap NOTIFY agentProfileChanged)
    Q_PROPERTY(QVariantMap agentModelProfile READ agentModelProfileMap NOTIFY agentProfileChanged)
    // Una herramienta va a cambiar algo y espera el permiso de la persona:
    // `tool` (su id), `title` (la pregunta), `text`, `accept` y `decline` (los
    // botones), `items` (de cada cosa `path`, `size`, `folder`
    // y `files`), `total` y `permanent` (no tiene vuelta atrás). Vacío si no
    // se espera nada. Se contesta con
    // `answerPermission`; parar la respuesta es no permitirlo.
    Q_PROPERTY(QVariantMap permission READ permission NOTIFY permissionChanged)
    // El motor se cerró por llevar un rato sin uso: la sesión sigue en Ready y
    // el mensaje siguiente lo vuelve a cargar.
    Q_PROPERTY(bool asleep READ asleep NOTIFY asleepChanged)
    // El Estudio está usando la tarjeta: ni el chat ni el agente cargan un
    // modelo ni aceptan mensajes hasta que acabe (ver `setAside`).
    Q_PROPERTY(bool aside READ aside NOTIFY asideChanged)
    // La mesa de trabajo de la conversación en pantalla (desk.hpp).
    Q_PROPERTY(hexcore::Desk* desk READ desk CONSTANT)
public:
    enum class State { Idle, Loading, Ready, Generating, Failed };
    Q_ENUM(State)

    explicit ChatSession(QObject* parent = nullptr);

    State state() const { return m_state; }
    // Hay un turno a medias, aunque el estado no sea `Generating`: el mensaje
    // que espera a que el motor despierte y la vuelta del modelo de texto tras
    // una imagen pasan por `Loading`. Lo que vacía o cambia la conversación o
    // el motor se guarda con esto, no con el estado.
    bool busy() const { return m_state == State::Generating || m_wakeTurn || imageBusy(); }
    bool waiting() const { return m_wakeTurn; }
    QString error() const { return m_error; }
    QString architecture() const { return m_runtime.model().architecture; }
    QString modelPath() const { return m_engine.modelPath(); }
    int contextLength() const { return m_runtime.model().maxSeqLen; }
    bool vision() const { return m_runtime.model().multimodal; }
    // true: formatea este cliente con la plantilla del HNF. false: formatea el motor.
    bool usesModelTemplate() const { return m_engine.usesTemplate(); }
    // Por qué no se usa la plantilla del modelo, si no se usa. Para diagnóstico.
    QString templateNote() const { return m_engine.templateNote(); }
    int contextUsed() const { return m_contextUsed > 0 ? m_contextUsed : m_contextGuess; }
    double tokensPerSecond() const { return m_tokensPerSecond; }
    // Mensajes antiguos que siguen en pantalla pero ya no se envían al modelo:
    // se recortan cuando la conversación no cabe en el contexto.
    int trimmedMessages() const { return m_trimmed; }
    // Cuántas veces se ha recortado esta conversación para que siguiera cabiendo.
    int compactions() const { return m_compactions; }
    bool summarized() const { return !m_card.isEmpty(); }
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
    QString saveError() const { return m_saveError; }
    ConversationListModel* conversations() { return &m_conversations; }
    // De dónde se busca y se lee en la web. Es de quien llama y debe vivir más
    // que la sesión. nullptr: no hay web.
    void setWeb(WebSource* web);
    // Se le puede dejar usar la web al modelo: hay fuente web y el modelo cargado
    // llama a herramientas con una sintaxis que este cliente sabe leer.
    bool webAvailable() const { return m_web != nullptr && canUseTools(); }
    // Hay con qué bajar un archivo de la red (`saveSource`).
    bool canDownload() const { return m_web != nullptr; }
    bool canUseTools() const { return m_engine.usesTemplate() && m_runtime.model().tools.usable(); }
    bool seesDesk() const;
    // La conversación guardada que hay en pantalla; 0 si aún no se ha guardado.
    qint64 currentConversation() const { return m_conversation; }
    // El modo agente: una conversación aparte de las del chat, con las
    // herramientas del catálogo que se le elijan en vez de las fijas del chat,
    // sin memoria entre conversaciones y con más llamadas por mensaje.
    QString mode() const { return m_mode; }
    void setMode(const QString& mode);
    bool agent() const { return m_mode == QLatin1String("agent"); }
    QVariantList agentCatalog() const { return m_agent.catalog(); }
    QStringList agentTools() const { return m_agent.chosen(); }
    void setAgentTools(const QStringList& tools);
    // Una de las del catálogo, por su id; nullptr si no está.
    ChatTool* agentTool(const QString& id) const { return m_agent.find(id); }
    // Añade una herramienta al catálogo del modo agente, detrás de las que
    // hay: así entran las que no trae Hex (un plugin MCP), sin tocar el turno.
    // Sale en el catálogo para que la persona la elija, y lo que devuelva
    // (`ToolResult::extra`) se enseña como lo de cualquier otra. No pasa a
    // ser de la sesión: si se destruye, sale sola. False si no se puede:
    // a media respuesta, sin `info().id`, o con un id o una función que ya hay.
    bool addAgentTool(ChatTool* tool);
    void removeAgentTool(ChatTool* tool);
    // Lo que la aplicación le cuenta al agente con cada mensaje de la persona
    // (sus observadores), según la conversación; vacío, nada.
    void setAgentNote(std::function<QString(qint64 conversation)> note) { m_agentNote = std::move(note); }
    QVariantMap permission() const { return m_agent.permission(); }
    Desk* desk() { return &m_desk; }
    Q_INVOKABLE void answerPermission(bool allowed);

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
    void setImageModel(const QString& path) { m_images.setModel(path); }
    QString imageModel() const { return m_images.model(); }
    void setImageChat(bool allowed);
    bool imageChat() const { return m_imageChat; }
    // Lo que el modelo cargado pide en el modo agente (agent_profile.hpp): lo del
    // catálogo y, encima, lo que la persona cambió en su equipo. Vale desde el
    // mensaje siguiente.
    void setAgentProfile(const AgentProfile& catalog, const QJsonObject& local = {});
    const AgentProfile& agentProfile() const { return m_agentProfile; }
    QVariantMap agentProfileMap() const { return m_agentProfile.toVariantMap(); }
    QVariantMap agentModelProfileMap() const { return m_agentModelProfile.toVariantMap(); }
    bool imageWorking() const { return m_images.busy(); }
    // La VRAM de la gráfica, en GB, para decidir si caben los dos modelos a la vez.
    // 0: no se sabe, y se cambia de uno a otro.
    void setVramGb(double gb) { m_vramGb = gb; }
    // Si hay que cerrar el modelo de texto para crear una imagen.
    bool imageNeedsSwap() const { return m_images.needsSwap(m_engine.modelPath(), m_vramGb); }
    RuntimeClient& imageRuntime() { return m_images.runtime(); }

    // Lanza `runtimePath --model modelPath` más los argumentos extra.
    Q_INVOKABLE void start(const QString& runtimePath, const QString& modelPath,
                           const QStringList& extraArguments = {});
    // Lo deja listo sin cargar el modelo, en reposo, como tras un rato sin uso:
    // se carga al empezar a escribir (`wake`) o con el primer mensaje. Así abrir
    // Hex no ocupa la tarjeta.
    void prepare(const QString& runtimePath, const QString& modelPath, const QStringList& extraArguments = {});
    // En reposo: empieza a cargar el modelo ya, sin esperar al mensaje (la
    // persona ha empezado a escribirlo). Si no, no hace nada.
    Q_INVOKABLE void wake();
    // Cierra el motor que haya y lanza otro: para cambiar de motor, de modelo o
    // de contexto. La conversación en pantalla se conserva. No hace nada a media
    // respuesta.
    Q_INVOKABLE void restart(const QString& runtimePath, const QString& modelPath,
                             const QStringList& extraArguments = {});
    // Cierra el motor para soltar la tarjeta (otro equipo va a usarla), como
    // tras un rato sin uso: el mensaje siguiente lo vuelve a cargar. Solo si
    // está listo y no trabaja.
    Q_INVOKABLE void releaseEngine() { unload(); }
    // Se aparta para que otro (el Estudio) use la tarjeta: cierra sus motores
    // y avisa con `cardFreed` cuando ya no ocupan nada. False si no puede: está
    // respondiendo o cargando. Con false vuelve; el modelo no se carga hasta
    // que haga falta, como tras un rato sin uso.
    bool setAside(bool on);
    bool aside() const { return m_aside; }
    // Tras cuántos minutos sin uso se cierra el motor para soltar la VRAM y la
    // RAM; 0, nunca. Cuenta desde que la sesión queda lista (al cargar o al
    // acabar una respuesta). La conversación se queda en pantalla y el mensaje
    // siguiente lanza el mismo motor otra vez y se la lleva entera.
    void setUnloadAfter(int minutes) { setUnloadAfterMs(qint64(qMax(0, minutes)) * 60000); }
    // Lo mismo en milisegundos, para las pruebas.
    void setUnloadAfterMs(qint64 ms);
    bool asleep() const { return m_engine.asleep(); }
    // El modelo cargado piensa antes de contestar si se le pide: lo anuncia el
    // motor, con las marcas que separan el razonamiento de la respuesta.
    bool canThink() const { return m_engine.usesTemplate() && m_runtime.model().thinks(); }
    QVariantMap modelSampling() const { return m_runtime.model().sampling.toVariantMap(); }
    // Cuánto se le deja pensar en los turnos siguientes: 0 nada, 1 poco, 2 medio,
    // 3 mucho. Es un tope de tokens de razonamiento y el esfuerzo que se le pasa a
    // la plantilla.
    int thinkingLevel() const { return m_thinkingLevel; }
    void setThinkingLevel(int level);
    // «Aceptar lo seguro»: lo que la herramienta marca como seguro
    // (`ToolPermission::safe`) se hace sin preguntar; lo demás, como siempre.
    bool acceptSafe() const { return m_acceptSafe; }
    void setAcceptSafe(bool on) { m_acceptSafe = on; }
    // Temperatura de muestreo de los turnos siguientes; negativa: no se
    // manda, y vale la del modelo (`modelSampling`) o, si no la trae, la del motor.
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
    // Un aviso de la aplicación en la conversación de agente que hay en pantalla:
    // el modelo lo recibe como tal, no como algo que dijera la persona, con lo que
    // ella pidió hacer entonces (`asked`). False si ahora no puede ser.
    bool sendNotice(const QString& text, const QString& asked);
    // Guarda en el disco una fuente de la web (un PDF), donde la persona diga.
    // El resultado llega en `sourceSaved`.
    Q_INVOKABLE void saveSource(const QString& url, const QUrl& target);
    // Un documento que creó el modelo (uno de `files` con `document`): lo escribe
    // donde diga la persona. El resultado llega también en `sourceSaved`, con la
    // `url` del documento.
    Q_INVOKABLE void saveDocument(const QVariantMap& file, const QUrl& target);
    // Pasa a la mesa documentos que creó el modelo (de los de `files`), como
    // ficheros de verdad: para seguir trabajando en ellos sin guardarlos y
    // cargarlos. Devuelve `count`, `folder` y `error` (vacío si fueron todos).
    Q_INVOKABLE QVariantMap toDesk(const QVariantList& files);
    // Descomprime un ZIP del equipo (ruta o dirección `file:`) en Documentos/Hex y
    // pone en la mesa lo que se puede leer. En otro hilo: acaba con `zipOnDesk`.
    Q_INVOKABLE void unpackToDesk(const QString& zip);
    // Para verlo: el de la mesa, si está en ella, o una copia temporal. Devuelve la ruta, o vacío.
    Q_INVOKABLE QString previewDocument(const QVariantMap& file);
    // Un texto pegado demasiado largo para ir como mensaje: se guarda en un
    // fichero temporal (`name`, sin extensión; el segundo lleva su número) para
    // adjuntarlo como un documento más. Devuelve la ruta, o vacío.
    Q_INVOKABLE QString keepPastedText(const QString& text, const QString& name);
    // A partir de cuántos caracteres un texto pegado de golpe va como adjunto.
    Q_INVOKABLE int pasteLimit() const;
    // Los caracteres de documentos que caben en un mensaje (medio contexto).
    Q_INVOKABLE int documentRoom() const;
    // Un fichero de texto llano que no cabe entero: el modelo recibirá el
    // principio y leerá el resto por tramos. De los demás no se sabe hasta
    // leerlos. `path`, una ruta o su dirección `file:`.
    Q_INVOKABLE bool readInParts(const QString& path) const;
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
    // La ancla arriba de la lista de la barra, o la suelta.
    Q_INVOKABLE bool pinConversation(qint64 conversation, bool pinned);
    // Lo que se busca en las conversaciones guardadas: la lista enseña solo las
    // que lo tienen (ver `ConversationStore::search`). Vacío: todas.
    QString conversationFilter() const { return m_filter; }
    void setConversationFilter(const QString& filter);

signals:
    void stateChanged();
    void modelChanged();
    void imageChatChanged();
    void imageWorkingChanged();
    void saveErrorChanged();
    void waitingChanged();
    void statsChanged();
    // Lo que va pasando en la conversación (ver ChatEvent). La lista de
    // `messages()` es uno de los que lo escuchan: se entera por aquí y por
    // ningún otro sitio.
    void chatEvent(const hexcore::ChatEvent& event);
    void storeChanged();
    void conversationChanged();
    void conversationFilterChanged();
    void modeChanged();
    void agentToolsChanged();
    void agentCatalogChanged();
    void agentProfileChanged();
    void permissionChanged();
    void thinkingLevelChanged();
    void webChanged();
    void asleepChanged();
    void asideChanged();
    // Apartada (`setAside`) y con sus motores ya cerrados.
    void cardFreed();
    // Acabó `unpackToDesk`: por qué no se pudo, vacío si está en la mesa.
    void zipOnDesk(const QString& problem);
    void sourceSaved(const QString& url, const QString& path, const QString& error);
    // Una herramienta quiere poner algo delante de la persona, al lado de la
    // conversación: `path` (un fichero del equipo), `page` (la dirección de
    // una página) o `document` (la ficha de un documento recién creado, como en
    // `files`).
    void showRequested(const QVariantMap& what);
    // Se borró una conversación guardada.
    void conversationRemoved(qint64 conversation);
    // Turnos de fondo (ver `runBackground`).
    void backgroundFinished(const QString& id, const QString& answer);
    void backgroundFailed(const QString& id, const QString& reason, bool yielded);
    void backgroundAvailable();

private:
    // chat_session.cpp: el motor de texto y su estado.
    void setState(State state, const QString& error = {});
    // Lo que le toca a la conversación cuando EngineHost lanza un motor y
    // cuando ese motor está listo.
    void engineLaunching();
    void engineReady();
    void unload();
    void resetEngine();
    // chat_session_turn.cpp: el turno de la persona.
    void dispatchTurn();
    // Pide el bloque de la memoria, una vez por conversación.
    void freezeMemory();
    // Lo que el modelo tiene delante de esta conversación, bloque incluido.
    QString shownText() const;
    // El bucle del turno: qué toca cuando el motor acaba un tramo.
    void blockCompleted(const QString& reason, const QString& visible);
    void showAnswer(const QString& raw, bool final);
    bool continueAnswer(const QString& reason, const QString& visible);
    void finishTurn(const QString& note, const QString& lastBlock, bool failed);
    void abandonTurn(const QString& why);
    void dropAttachments();
    // chat_session_room.cpp: suelta los turnos más antiguos; si antes hay que
    // resumirlos (`makesCards`), lo deja pedido en `m_turn.needsCard`.
    bool dropOldest();
    int oldestToDrop() const;
    void removeOldest(int count);
    qsizetype messageChars(const QJsonValue& message) const;
    // chat_session_card.cpp: el resumen con el que se compacta.
    bool makesCards() const;
    int cardTokens() const;
    QString systemText() const;
    double charsPerToken() const;
    void considerCard();
    bool startCard();
    bool waitForCard();
    bool readerWaits(const ChatTool* tool);
    void cardFinished(const QString& written);
    void applyCard(const QString& card);
    // Hace sitio: primero los turnos más antiguos; si no hay, acorta lo que
    // devolvieron las herramientas de este mensaje (shrinkToolRounds).
    bool makeRoom();
    bool shrinkToolRounds();
    // Las vueltas de este mensaje como mensajes para la plantilla, sin las
    // que ya no caben (foldedRounds), con una lista de lo que hicieron.
    QJsonArray turnToolMessages() const;
    int headroom() const;
    int promptEstimate(const QString& system) const;
    // chat_session_tools.cpp: las herramientas del turno.
    bool takeToolCalls(const QString& reason, const QString& visible);
    QString openCall(const QString& raw) const;
    QString deskFileIn(const QString& call) const;
    // La respuesta precedida de lo que el modelo dijo antes de sus llamadas en este turno.
    QString withSaid(const QString& answer) const;
    void runNextTool();
    void toolFinished(const ToolResult& result);
    QJsonArray closeRound();
    // Parar a media vuelta: si algo ya cambió en el equipo, la vuelta se
    // guarda con lo hecho y lo que no llegó a hacerse.
    bool stopTools();
    void closeStopped();
    void resetTools();
    void plug(ChatTool* tool);
    // Cómo llamar a la carpeta de lo que pase a la mesa: la conversación.
    QString projectName() const;
    // Contar lo que pasa: `tell` siempre; `tellTurn` y los `show…` solo con un
    // turno en curso, y los `show…` de texto solo si cambia lo que se ve.
    void tell(const ChatEvent& event);
    void tellTurn(const ChatEvent& event);
    void showText(const QString& text);
    void showThinking(const QString& thinking);
    void showActivity(const QString& activity, const QString& kind = QStringLiteral("web"));
    void showReading(int processed, int total);
    void showWriting(const QString& answer);
    void showThinkingAhead();
    void showRound(const QJsonArray& round);
    void showList(ChatEvent::Type type, const QVariantList& items);
    void tellFinished(const QString& note);
    // Las herramientas que se le ofrecen en este mensaje (con `web`, la web si se puede).
    void chooseTools(bool web);
    bool deskIndexSent(const QString& index) const;
    void addDeskIndex();
    bool addAgentNotes();
    bool deskWork() const;   // hay ficheros en la mesa y el modelo puede con ellos
    void keepOnDesk(ToolResult* result);
    bool createdHere(const QString& path) const;
    QString deskCopy(const QVariantMap& file) const;
    // Si en este mensaje tiene herramientas, la web o las imágenes.
    bool turnTools() const { return m_toolBox.any(); }
    // La temperatura de este turno: en el agente, la del perfil del modelo si la dice.
    double turnTemperature() const { return agent() ? m_agentProfile.turnTemperature(m_temperature) : m_temperature; }
    bool turnWeb() const { return m_toolBox.isActive(&m_webTools); }
    bool turnImages() const { return m_toolBox.isActive(m_imageTool); }
    // chat_session_images.cpp: dijo que la imagen estaba hecha sin pedirla.
    bool nudgeForImage(const QString& reason, const QString& visible);
    // chat_session_tools.cpp: tras usar herramientas acabó sin decir nada.
    bool nudgeForAnswer(const QString& reason, const QString& visible);
    // chat_session_tools.cpp: con un plan, acabó con pasos sin hacer.
    bool continuePlan(const QString& reason, const QString& visible);
    bool planning() const;
    int pageRoom() const;
    QStringList modelMarks() const;
    // chat_session_images.cpp: lo que une la sesión con ImageMaker (darle
    // sitio, volver a cargar el de texto y seguir el turno con el resultado).
    void connectImages();
    QString beginImage(const ToolCall& call);
    void imageFinished(const ToolResult& result, bool textClosed);
    void deliverImage();
    // Hay una imagen en curso, o se vuelve a cargar el de texto tras ella.
    bool imageBusy() const { return m_images.busy() || m_restoringText; }
    void showGenerated();
    QVariantList roundImages(const QJsonArray& rounds) const;
    // chat_session_store.cpp: las conversaciones guardadas.
    void clearConversation();
    void reloadConversations();
    void saveTurn(const QString& answer, const QString& note, bool accepted);
    // Las vueltas ya cerradas del turno en curso, guardadas en el acto: si Hex
    // muere antes del final, lo hecho con las herramientas no se pierde.
    void saveProgress();
    void setSaveError(const QString& error);
    QString m_saveError;


    // El motor de texto y su ciclo de vida; `m_runtime` es su cliente, por
    // donde van los turnos.
    EngineHost m_engine;
    RuntimeClient& m_runtime = m_engine.client();
    BackgroundTurns m_background{m_runtime};
    MessageModel m_messages;
    State m_state = State::Idle;
    QString m_error;

    // chat_session_aside.cpp: apartada mientras otro usa la tarjeta, si ya la
    // ha dejado, y el motor que se eligió entre tanto.
    void checkCard();
    void parkNext();
    struct NextEngine { QString runtime, model; QStringList arguments; };
    std::optional<NextEngine> m_nextEngine;
    bool m_aside = false;
    bool m_cardFree = false;

    // Lo que se envía al modelo: los turnos terminados que aún caben.
    QJsonArray m_history;
    // Cuando formatea el motor: si su KV contiene exactamente `m_history`. Si no,
    // el turno siguiente lo vacía y le reenvía la conversación entera.
    bool m_synced = true;
    int m_trimmed = 0;
    int m_compactions = 0;
    // La ficha de lo que ya no se le manda, el turno en el que la escribe, cuántos
    // mensajes se sueltan con ella (y cuántos como mucho) y cuántas veces seguidas ha fallado.
    QString m_card;
    detail::CardTurn* m_cardTurn = nullptr;
    int m_cardDrops = 0;
    int m_cardMost = 0;
    bool m_cardShort = false;   // no pudo abarcar todo lo que había que soltar
    int m_cardTries = 0;
    // Con qué se hizo el último prompt (y `m_lastSystem`), para pedirla igual.
    QJsonArray m_sentTools;
    int m_sentLevel = 0;
    // Tras compactar, hasta que el motor lo diga: cuánto ocupa, a ojo, y cuántos
    // caracteres iban en un token.
    int m_contextGuess = 0;
    double m_charsPerToken = 0;

    // El turno en curso; de cero entre turnos (ver TurnState).
    TurnState m_turn;
    // Cuántas imágenes de `m_history`, en orden, se da por hecho que el motor
    // tiene en el KV. Si la cuenta falla el motor lo dice y se rehace de cero.
    int m_engineImages = 0;
    // Si al motor se le ha dado alguna imagen desde que se vació: mientras la
    // tenga, no se puede reaprovechar para otra conversación (`clearConversation`).
    bool m_engineSawImages = false;
    int m_blockTokens = 1024;
    int m_pastedTexts = 0;
    double m_temperature = -1;
    int m_thinkingLevel = 0;
    bool m_acceptSafe = false;
    // Soltar el modelo sin uso: el reloj y si hay un turno esperando a que
    // vuelva a cargarse (cerrarlo y volver a cargarlo lo hace EngineHost).
    QTimer m_idleTimer;
    // Lo que llega del motor se pinta a ratos (cada ~33 ms), no con cada token:
    // repintar reescanea toda la respuesta y despierta la vista entera. Es el
    // único ritmo: la vista pinta en cuanto le llega.
    QTimer m_showTimer;
    qint64 m_unloadMs = 0;
    bool m_wakeTurn = false;
    // Lo pone o lo quita avisando; `takeWakeTurn` lo quita y dice si estaba.
    void setWakeTurn(bool on);
    bool takeWakeTurn();
    // Un mensaje que llegó con el modelo sin cargar nunca (desde el móvil): sin
    // saber aún su contexto ni si ve imágenes no se puede preparar, así que se
    // guarda y se manda en cuanto carga.
    struct HeldSend { QString text; QStringList images, documents; bool web = false; QString asked = {}; };
    std::optional<HeldSend> m_heldSend;
    void submit(const HeldSend& message);
    QStringList m_attachments;   // ids de los adjuntos subidos para el turno en curso
    int m_contextUsed = 0;
    int m_lastPrefillReused = 0;
    double m_tokensPerSecond = 0;

    WebSource* m_web = nullptr;
    // Las herramientas del chat, en el orden en que se declaran y se explican
    // (la web, documentos, imágenes), y cuáles valen en el mensaje en curso.
    WebTools m_webTools;
    WeatherTool m_weatherTool;
    ChatTool* m_documentTool = nullptr;
    // Los documentos adjuntos a esta conversación, para seguir leyéndolos.
    detail::DocumentReader* m_documentReader = nullptr;
    // El plan de una tarea de muchos pasos en el agente (`update_plan`).
    detail::PlanTool* m_planTool = nullptr;
    // La mesa de trabajo y sus herramientas.
    Desk m_desk;
    // Los ZIP que la persona adjuntó en esta conversación: nombre y ruta.
    QMap<QString, QString> m_zips;
    detail::DeskTool* m_deskTool = nullptr;
    detail::AgentDesk* m_agentDesk = nullptr;
    void keepDocument(const StoredDocument& document);
    // La ficha de la persona, que lleva el modelo (`remember` y `forget`).
    ChatTool* m_memoryTool = nullptr;
    ChatTool* m_recallTool = nullptr;
    ChatTool* m_zipTool = nullptr;     // en el chat, con lo que hay en la conversación
    ChatTool* m_toDeskTool = nullptr;  // lo creado en el chat, a la mesa
    ChatTool* m_filePacker = nullptr;  // en el agente, con lo que hay en el equipo
    ChatTool* m_imageTool = nullptr;
    ToolBox m_toolBox;
    // Imágenes: las hace ImageMaker; aquí, si se pueden pedir, la VRAM y el
    // resultado mientras vuelve el modelo de texto.
    ImageMaker m_images;
    bool m_imageChat = true;
    AgentProfile m_agentProfile;
    AgentProfile m_agentModelProfile;
    double m_vramGb = 0;
    bool m_restoringText = false;    // se vuelve a cargar el de texto tras una imagen
    ToolResult m_imageResult;        // lo que se le dará al modelo cuando vuelva
    // Las instrucciones de sistema con las que se formateó el último prompt.
    QString m_lastSystem;
    // La memoria y su bloque, congelado al empezar la conversación (ver MemoryHooks).
    memory::MemoryHooks* m_memory = nullptr;
    QString m_memoryBlock;
    QString m_memoryNote;  // `MemoryHooks::closingNote`, congelada con el bloque
    bool m_memoryFrozen = false;
    bool m_keepNotes = false;  // el modelo lleva la ficha; congelado también
    // La mesa y el lector de documentos, una vez entran en la conversación, se
    // quedan hasta que acaba (ver `chooseTools`).
    bool m_keepDesk = false;
    bool m_keepReader = false;
    QString m_personality;
    QString m_personalityBlock;    // la que vale en esta conversación

    // El modo agente: el modo en pantalla y sus herramientas (el catálogo,
    // las elegidas y la que espera permiso).
    QString m_mode = QStringLiteral("chat");
    AgentToolset m_agent;
    std::function<QString(qint64)> m_agentNote;
    // La memoria de este turno: en modo agente, ninguna.
    memory::MemoryHooks* turnMemory() const { return agent() ? nullptr : m_memory; }

    ConversationStore* m_store = nullptr;
    ConversationListModel m_conversations;
    QString m_filter;
    qint64 m_conversation = 0;
};

}
