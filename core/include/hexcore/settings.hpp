#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include <memory>

class QSettings;

#include "hexcore/personality.hpp"

namespace hexcore {

// Los ajustes de la persona: qué motor y qué modelo se cargan, con cuánto
// contexto, y cómo se conversa. Se guardan en un fichero de texto (`open`); sin
// fichero viven solo en memoria, que es lo que usan las pruebas.
//
// Aquí no hay nada que describa al modelo: eso lo anuncia el motor al cargarlo.
class Settings : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString runtimePath READ runtimePath NOTIFY engineChanged)
    Q_PROPERTY(QString modelPath READ modelPath NOTIFY engineChanged)
    Q_PROPERTY(int contextTokens READ contextTokens NOTIFY engineChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY engineChanged)
    Q_PROPERTY(QString imageModelPath READ imageModelPath WRITE setImageModelPath NOTIFY imageModelChanged)
    Q_PROPERTY(double temperature READ temperature WRITE setTemperature NOTIFY temperatureChanged)
    Q_PROPERTY(int thinking READ thinking WRITE setThinking NOTIFY thinkingChanged)
    // Modo agente: hacer sin preguntar lo que no tiene nada que perder.
    Q_PROPERTY(bool acceptSafe READ acceptSafe WRITE setAcceptSafe NOTIFY acceptSafeChanged)
    Q_PROPERTY(int unloadMinutes READ unloadMinutes WRITE setUnloadMinutes NOTIFY unloadMinutesChanged)
    Q_PROPERTY(bool expertsOnCpu READ expertsOnCpu WRITE setExpertsOnCpu NOTIFY expertsOnCpuChanged)
    // El ancho del panel lateral de la ventana, en píxeles.
    Q_PROPERTY(int sidePanelWidth READ sidePanelWidth WRITE setSidePanelWidth NOTIFY sidePanelWidthChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
    Q_PROPERTY(QString accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(bool webAllowed READ webAllowed WRITE setWebAllowed NOTIFY webAllowedChanged)
    Q_PROPERTY(bool startWithSystem READ startWithSystem WRITE setStartWithSystem NOTIFY startWithSystemChanged)
    Q_PROPERTY(bool keepInBackground READ keepInBackground WRITE setKeepInBackground NOTIFY keepInBackgroundChanged)
    Q_PROPERTY(bool memoryEnabled READ memoryEnabled WRITE setMemoryEnabled NOTIFY memoryEnabledChanged)
    Q_PROPERTY(bool lanAccess READ lanAccess WRITE setLanAccess NOTIFY lanAccessChanged)
    Q_PROPERTY(bool tailscaleAccess READ tailscaleAccess WRITE setTailscaleAccess NOTIFY tailscaleAccessChanged)
    Q_PROPERTY(QString assistantName READ assistantName WRITE setAssistantName NOTIFY personalityChanged)
    Q_PROPERTY(QString userName READ userName WRITE setUserName NOTIFY personalityChanged)
    Q_PROPERTY(QString assistantTone READ assistantTone WRITE setAssistantTone NOTIFY personalityChanged)
    Q_PROPERTY(QString assistantInstructions READ assistantInstructions WRITE setAssistantInstructions NOTIFY personalityChanged)
    Q_PROPERTY(QString searchEngine READ searchEngine WRITE setSearchEngine NOTIFY searchChanged)
    Q_PROPERTY(QString activeSearchEngine READ activeSearchEngine NOTIFY searchChanged)
    Q_PROPERTY(QString dataFolder READ dataFolder NOTIFY dataFolderChanged)
    Q_PROPERTY(QString modelsFolder READ modelsFolder WRITE setModelsFolder NOTIFY modelsChanged)
    Q_PROPERTY(QString catalogUrl READ catalogUrl WRITE setCatalogUrl NOTIFY modelsChanged)
    Q_PROPERTY(QString engineFolder READ engineFolder NOTIFY dataFolderChanged)
    Q_PROPERTY(QString engineManifest READ engineManifest WRITE setEngineManifest NOTIFY engineSourceChanged)
    // El motor de otro equipo (settings_remote.cpp).
    Q_PROPERTY(bool remoteEngine READ remoteEngine NOTIFY engineChanged)
    Q_PROPERTY(QString remoteName READ remoteName NOTIFY remoteServerChanged)
    Q_PROPERTY(bool remotePaired READ remotePaired NOTIFY remoteServerChanged)
    Q_PROPERTY(QString remoteModel READ remoteModel NOTIFY engineChanged)
    Q_PROPERTY(QString remoteImageModel READ remoteImageModel NOTIFY imageModelChanged)
    Q_PROPERTY(QString activeModel READ activeModel NOTIFY engineChanged)
    Q_PROPERTY(QString activeRuntime READ activeRuntime NOTIFY engineChanged)
    Q_PROPERTY(bool activeConfigured READ activeConfigured NOTIFY engineChanged)
    Q_PROPERTY(QString activeImageModel READ activeImageModel NOTIFY imageModelChanged)
    // Los últimos modelos con que se generó en el Estudio (settings_studio.cpp):
    // la ruta, o el nombre del fichero si es de otro equipo; vacío, sin elegir.
    Q_PROPERTY(QString studioImageModel READ studioImageModel WRITE setStudioImageModel NOTIFY studioChanged)
    Q_PROPERTY(QString studioVideoModel READ studioVideoModel WRITE setStudioVideoModel NOTIFY studioChanged)
    Q_PROPERTY(bool lendEngine READ lendEngine WRITE setLendEngine NOTIFY lendEngineChanged)
    Q_PROPERTY(bool setupDone READ setupDone WRITE setSetupDone NOTIFY setupChanged)
    Q_PROPERTY(int setupStep READ setupStep WRITE setSetupStep NOTIFY setupChanged)
public:
    explicit Settings(QObject* parent = nullptr);
    ~Settings() override;

    // Lee los ajustes de ese fichero (si existe) y desde ahora guarda en él.
    void open(const QString& file);

    QString runtimePath() const { return m_runtime; }
    QString modelPath() const { return m_model; }
    // Tamaño del contexto en tokens; 0: lo elige el motor según la memoria libre.
    int contextTokens() const { return m_context; }
    // Hay motor y modelo elegidos.
    bool configured() const { return !m_runtime.isEmpty() && !m_model.isEmpty(); }
    // Los argumentos del motor que salen de estos ajustes, sin el modelo.
    Q_INVOKABLE QStringList engineArguments() const;

    // Motor, modelo y contexto cambian juntos: cualquiera de ellos obliga a
    // recargar el modelo, y `engineChanged` se emite una sola vez.
    Q_INVOKABLE void setEngine(const QString& runtimePath, const QString& modelPath, int contextTokens);
    // Lo mismo, solo para esta ejecución: no se escribe en el fichero (lo que se
    // da por línea de comandos). Un `setEngine` posterior sí lo guarda.
    void overrideEngine(const QString& runtimePath, const QString& modelPath, int contextTokens);

    // El modelo de imagen elegido (un .hnf de `image_models` del catálogo);
    // vacío, ninguno. No se carga con el de chat: se guarda aparte y cambiarlo no
    // recarga nada.
    QString imageModelPath() const { return m_imageModel; }
    void setImageModelPath(const QString& path);

    // Temperatura de muestreo; negativa: la que tenga el motor por defecto.
    double temperature() const { return m_temperature; }
    void setTemperature(double temperature);

    // Cuánto se deja pensar al modelo antes de contestar: 0 nada, 1 poco,
    // 2 medio, 3 mucho. Solo cuenta con un modelo que piense.
    int thinking() const { return m_thinking; }
    void setThinking(int level);
    bool acceptSafe() const { return m_acceptSafe; }
    void setAcceptSafe(bool on);

    // Tras cuántos minutos sin uso se suelta el modelo (se cierra el motor y se
    // libera la memoria): 5, 10, 30 o 60; 0, nunca. De entrada, 10.
    int unloadMinutes() const { return m_unloadMinutes; }
    void setUnloadMinutes(int minutes);
    // Experimental: en un modelo con expertos que no caben todos en la
    // gráfica, que el motor decida al cargar si calcula en la CPU los que no
    // caben (`HELIOS_EXPERTOS_CPU=auto`). Apagado de entrada.
    bool expertsOnCpu() const { return m_expertsOnCpu; }
    void setExpertsOnCpu(bool on);
    int sidePanelWidth() const { return m_sidePanelWidth; }
    void setSidePanelWidth(int width);
    static const int kDefaultUnloadMinutes = 10;

    // Idioma de la interfaz: "en", "es" o vacío para el del sistema.
    QString language() const { return m_language; }
    void setLanguage(const QString& language);

    // Los temas y los acentos que hay, por su id y en el orden en que se
    // enseñan. Es la lista: `setTheme`/`setAccent` no aceptan otro, y la
    // ventana (Theme.qml) y la página del móvil (phone-agent.js) tienen que
    // traer los colores de cada uno (lo comprueba una prueba).
    static QStringList themes();
    static QStringList accents();
    // El tema de la interfaz: "graphite" (el de entrada), "black" o "light".
    QString theme() const { return m_theme; }
    void setTheme(const QString& theme);
    // El color de acento: mint, blue, violet, amber, rose o neutral.
    QString accent() const { return m_accent; }
    void setAccent(const QString& accent);

    // Si el modelo puede buscar y leer en la web cuando lo necesite. Él decide
    // en cada mensaje si le hace falta; esto solo se lo permite o no. Encendido
    // de entrada.
    bool webAllowed() const { return m_webAllowed; }
    void setWebAllowed(bool allowed);

    // Que Hex se abra en segundo plano al iniciar sesión en el equipo (solo
    // vale en un Hex instalado: lo apunta `SystemStart`). Encendido de entrada.
    bool startWithSystem() const { return m_startWithSystem; }
    void setStartWithSystem(bool on);
    // Que cerrar la ventana la esconda y Hex siga (el móvil, el motor
    // prestado), con su icono junto al reloj. Encendido de entrada.
    bool keepInBackground() const { return m_keepInBackground; }
    void setKeepInBackground(bool on);

    // Las herramientas del modo agente que la persona tiene encendidas (sus
    // ids): valen para todas las conversaciones de agente. `agentToolsChosen`
    // es false mientras no haya tocado nada: entonces van las de entrada.
    bool agentToolsChosen() const { return m_agentToolsChosen; }
    QStringList agentTools() const { return m_agentTools; }
    void setAgentTools(const QStringList& tools);
    // Como si no se hubiera elegido nunca: vuelven a ir las de entrada.
    void forgetAgentTools();
    // Lo que la persona cambió del perfil de agente de un modelo (por el nombre
    // de su fichero), con las claves del bloque `agent` del catálogo: lo que no
    // está sigue al catálogo y null es «lo de cualquier modelo»
    // (AgentProfile::overriddenBy). Vacío: todo como diga el catálogo.
    QJsonObject agentOverride(const QString& modelPath) const;
    Q_INVOKABLE QVariantMap agentOverrideMap(const QString& modelPath) const { return agentOverride(modelPath).toVariantMap(); }
    // Cambia o quita (con `value` sin valor) una clave.
    Q_INVOKABLE void setAgentOverride(const QString& modelPath, const QString& key, const QVariant& value);
    Q_INVOKABLE void forgetAgentOverride(const QString& modelPath);

    // La memoria entre conversaciones (Configuración › Memoria). Encendida de entrada.
    bool memoryEnabled() const { return m_memoryEnabled; }
    void setMemoryEnabled(bool enabled);

    // Acceso externo › Red local: usar Hex desde el móvil en la red de casa.
    // Apagado de entrada; mientras lo está, Hex no escucha nada.
    bool lanAccess() const { return m_lanAccess; }
    void setLanAccess(bool enabled);
    // El acceso desde el móvil por Tailscale; apagado de entrada.
    bool tailscaleAccess() const { return m_tailscaleAccess; }
    void setTailscaleAccess(bool enabled);

    // Configuración › Personalidad. El tono: "neutral", "warm", "formal" o
    // "direct". Las instrucciones se cortan a `kMaxInstructions`.
    QString assistantName() const { return m_personality.name; }
    void setAssistantName(const QString& name);
    QString userName() const { return m_personality.userName; }
    void setUserName(const QString& name);
    QString assistantTone() const { return m_personality.tone; }
    void setAssistantTone(const QString& tone);
    QString assistantInstructions() const { return m_personality.instructions; }
    void setAssistantInstructions(const QString& text);
    const Personality& personality() const { return m_personality; }

    // El buscador elegido: "duckduckgo", "tavily", "brave" o "searxng".
    QString searchEngine() const { return m_searchEngine; }
    void setSearchEngine(const QString& engine);
    // El que se usa de verdad: el elegido si tiene lo que necesita (su clave o,
    // en SearXNG, la dirección del servidor); si no, DuckDuckGo.
    QString activeSearchEngine() const;

    // Lo que necesita cada buscador. Las claves van en un fichero aparte de los
    // ajustes (`search-keys.ini`, junto a ellos y solo para esta persona) y no
    // vuelven a la pantalla: de ellas solo se enseña cómo acaban.
    QString searchCredential(const QString& engine) const { return m_credentials.value(engine); }
    // Guarda la clave (o la dirección) de ese buscador; vacía, la quita.
    // Devuelve vacío si se guardó y, si no, por qué no.
    Q_INVOKABLE QString setSearchCredential(const QString& engine, const QString& credential);
    Q_INVOKABLE bool hasSearchCredential(const QString& engine) const { return m_credentials.contains(engine); }
    // Para enseñar: el final de una clave («…a1b2») o la dirección de SearXNG entera.
    Q_INVOKABLE QString searchCredentialHint(const QString& engine) const;
    // Pide una búsqueda de prueba con lo guardado de ese buscador: sale por
    // `searchTestRequested` (quien busca la hace) y el resultado vuelve con
    // `reportSearchTest`, que lo anuncia en `searchTested`.
    Q_INVOKABLE void testSearch(const QString& engine);
    void reportSearchTest(const QString& engine, int results, const QString& error);

    // La carpeta donde está el fichero de ajustes, para enseñarla; vacía si no
    // se guarda nada.
    QString dataFolder() const { return m_folder; }

    // Dónde se guardan los modelos que se bajan del catálogo. De entrada,
    // `models` dentro de la carpeta de datos; vacía si no se guarda nada.
    QString modelsFolder() const;
    void setModelsFolder(const QString& folder);
    // De dónde se lee el catálogo de modelos. De entrada, `kDefaultCatalog`.
    QString catalogUrl() const { return m_catalogUrl; }
    void setCatalogUrl(const QString& url);
    // El catálogo publicado de la comunidad, en Hugging Face.
    static const char* const kDefaultCatalog;

    // Dónde se instalan los motores que se bajan: `engine` dentro de la carpeta
    // de datos; vacía si no se guarda nada.
    QString engineFolder() const;
    // De dónde se lee qué motor hay publicado. De entrada, el de las releases de
    // Hector-engine-v1.1 para esta plataforma (`defaultEngineManifest`).
    QString engineManifest() const { return m_engineManifest; }
    void setEngineManifest(const QString& url);

    // La bienvenida del primer arranque. `setupDone`: ya se hizo (o Hex ya estaba
    // configurado de antes, que al abrir el fichero cuenta como hecha), así que no
    // vuelve a salir sola; `setupStep`, el paso donde se quedó si se cerró a medias.
    bool setupDone() const { return m_setupDone; }
    void setSetupDone(bool done);
    int setupStep() const { return m_setupStep; }
    void setSetupStep(int step);

    // El motor puede ser el de otro equipo de casa, que lo presta
    // (`EngineServer`). Con `remoteEngine`, el motor y los modelos activos son
    // los de ese equipo: `activeRuntime` es su dirección
    // (`RuntimeClient::remoteAddress`: la de casa y luego la de Tailscale) y
    // los modelos se nombran por su fichero. Lo de este equipo (`runtimePath`,
    // `modelPath`, `imageModelPath`) se queda guardado para cuando se vuelva.
    // La clave va aparte, en `engine-link.ini`.
    bool remoteEngine() const { return m_remote.use; }
    Q_INVOKABLE void setRemoteEngine(bool use);
    QString remoteName() const { return m_remote.name; }
    // Emparejado: tiene su clave y sabe con qué equipo habla. Un
    // emparejamiento de antes del cifrado no lo sabe: hay que repetirlo.
    bool remotePaired() const { return !m_remote.key.isEmpty() && !m_remote.serverKey.isEmpty(); }
    QString remoteKey() const { return m_remote.key; }
    // La clave pública del equipo emparejado: la que se le exige al conectar.
    QByteArray remoteServerKey() const { return m_remote.serverKey; }
    QStringList remoteHosts() const;
    // Lo que da el otro equipo al emparejar.
    void setRemoteServer(const QString& name, const QString& lanAddress, const QString& tailscaleAddress, int port,
                         const QString& key, const QByteArray& serverKey);
    // La dirección de Tailscale cambia poco, pero se sabe cada vez que se le habla.
    void setRemoteTailscale(const QString& address);
    Q_INVOKABLE void forgetRemoteServer();
    QString remoteModel() const { return m_remote.model; }
    Q_INVOKABLE void setRemoteModel(const QString& file);
    QString remoteImageModel() const { return m_remote.imageModel; }
    Q_INVOKABLE void setRemoteImageModel(const QString& file);
    // Lo que se usa ahora, de este equipo o del otro.
    QString activeRuntime() const;
    QString activeModel() const { return m_remote.use ? m_remote.model : m_model; }
    QString activeImageModel() const { return m_remote.use ? m_remote.imageModel : m_imageModel; }
    bool activeConfigured() const;
    QString studioImageModel() const { return m_studioImageModel; }
    void setStudioImageModel(const QString& model);
    QString studioVideoModel() const { return m_studioVideoModel; }
    void setStudioVideoModel(const QString& model);
    // Prestar el motor de este equipo a otro (`remote/lend_engine`).
    bool lendEngine() const { return m_lendEngine; }
    void setLendEngine(bool lend);

    // La ruta de un fichero elegido en un diálogo, que llega como URL.
    Q_INVOKABLE static QString localPath(const QUrl& url);

signals:
    void engineChanged();
    void imageModelChanged();
    void temperatureChanged();
    void thinkingChanged();
    void acceptSafeChanged();
    void unloadMinutesChanged();
    void expertsOnCpuChanged();
    void sidePanelWidthChanged();
    void languageChanged();
    void themeChanged();
    void accentChanged();
    void webAllowedChanged();
    void startWithSystemChanged();
    void keepInBackgroundChanged();
    void agentOverridesChanged();
    void memoryEnabledChanged();
    void lanAccessChanged();
    void tailscaleAccessChanged();
    void personalityChanged();
    void searchChanged();
    void searchTestRequested(const QString& engine, const QString& credential);
    void searchTested(const QString& engine, int results, const QString& error);
    void dataFolderChanged();
    void modelsChanged();
    void engineSourceChanged();
    void setupChanged();
    void remoteServerChanged();
    void lendEngineChanged();
    void studioChanged();

private:
    void openRemote();
    void openStudio();
    void storeRemote();
    void store(const QString& key, const QVariant& value);

    std::unique_ptr<QSettings> m_file;
    QString m_runtime;
    QString m_model;
    QString m_imageModel;
    int m_context = 0;
    double m_temperature = -1;
    int m_thinking = 0;
    bool m_acceptSafe = false;
    int m_unloadMinutes = kDefaultUnloadMinutes;
    bool m_expertsOnCpu = false;
    int m_sidePanelWidth = 520;
    QString m_language;
    QString m_theme = QStringLiteral("graphite");
    QString m_accent = QStringLiteral("mint");
    void storeCredentials();

    bool m_webAllowed = true;
    bool m_startWithSystem = true;
    bool m_keepInBackground = true;
    bool m_agentToolsChosen = false;
    QStringList m_agentTools;
    QJsonObject m_agentOverrides;    // nombre del fichero → bloque
    void storeAgentOverrides();
    bool m_memoryEnabled = true;
    bool m_lanAccess = false;
    bool m_tailscaleAccess = false;
    Personality m_personality;
    QString m_searchEngine = QStringLiteral("duckduckgo");
    QHash<QString, QString> m_credentials;
    QString m_keysFile;
    QString m_folder;
    QString m_modelsFolder;   // la elegida; vacía: la de entrada
    QString m_catalogUrl;
    QString m_engineManifest;
    bool m_setupDone = false;
    int m_setupStep = 0;
    struct Remote {
        bool use = false;
        QString name, lan, tailscale, key, model, imageModel;
        QByteArray serverKey;
        int port = 0;
    } m_remote;
    bool m_lendEngine = false;
    QString m_studioImageModel, m_studioVideoModel;
};

}
