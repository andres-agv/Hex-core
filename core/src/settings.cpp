#include "hexcore/settings.hpp"

#include "hexcore/engine_manager.hpp"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSettings>

namespace hexcore {

namespace {
const QLatin1String kRuntime("engine/runtime");
const QLatin1String kModel("engine/model");
const QLatin1String kContext("engine/context");
const QLatin1String kImageModel("engine/image_model");
const QLatin1String kTemperature("chat/temperature");
const QLatin1String kThinking("chat/thinking");
const QLatin1String kAcceptSafe("agent/accept_safe");
const QLatin1String kUnload("engine/unload_minutes");
const QLatin1String kExpertsOnCpu("engine/experts_on_cpu");
const QLatin1String kSidePanel("interface/side_panel_width");
// Lo que se puede elegir para soltar el modelo; 0 es «siempre cargado».
const QList<int> kUnloadChoices{0, 5, 10, 30, 60};
const QLatin1String kLanguage("interface/language");
const QLatin1String kTheme("interface/theme");
const QStringList kThemes = {QStringLiteral("graphite"), QStringLiteral("black"), QStringLiteral("light")};
const QLatin1String kAccent("interface/accent");
const QStringList kAccents = {QStringLiteral("mint"), QStringLiteral("blue"), QStringLiteral("violet"),
                              QStringLiteral("amber"), QStringLiteral("rose"), QStringLiteral("neutral")};
const QLatin1String kWebAllowed("web/allowed");
const QLatin1String kStartWithSystem("system/start_with_system");
const QLatin1String kKeepInBackground("system/keep_in_background");
const QLatin1String kAgentTools("agent/tools");
// Lo elegido se guardó con un Hex que ya tenía los observadores.
const QLatin1String kKnowsWatchers("agent/knows_watchers");
const QLatin1String kAgentOverrides("agent/profiles");
const QLatin1String kMemoryEnabled("memory/enabled");
const QLatin1String kLanAccess("remote/lan");
const QLatin1String kTailscaleAccess("remote/tailscale");
const QLatin1String kAssistantName("assistant/name");
const QLatin1String kUserName("assistant/user_name");
const QLatin1String kAssistantTone("assistant/tone");
const QLatin1String kAssistantInstructions("assistant/instructions");
const QStringList kTones = {QStringLiteral("neutral"), QStringLiteral("warm"), QStringLiteral("formal"),
                            QStringLiteral("direct")};
const QLatin1String kModelsFolder("models/folder");
const QLatin1String kCatalog("models/catalog");
const QLatin1String kEngineManifest("engine/manifest");
const QLatin1String kSetupDone("setup/done");
const QLatin1String kSetupStep("setup/step");
const QLatin1String kSearchEngine("web/search_engine");
// Donde estaba la clave de Tavily antes de tener su propio fichero.
const QLatin1String kOldTavilyKey("web/tavily_key");
const QStringList kEngines = {QStringLiteral("duckduckgo"), QStringLiteral("tavily"), QStringLiteral("brave"),
                              QStringLiteral("searxng")};
// Cómo empiezan las claves de cada servicio: una que no empieza así se rechaza
// al guardarla, no cuando falla la primera búsqueda.
const QHash<QString, QString> kPrefixes = {{QStringLiteral("tavily"), QStringLiteral("tvly-")}};
const QHash<QString, QString> kNames = {{QStringLiteral("tavily"), QStringLiteral("Tavily")},
                                        {QStringLiteral("brave"), QStringLiteral("Brave")},
                                        {QStringLiteral("searxng"), QStringLiteral("SearXNG")}};

QString clean(const QString& path) {
    const QString trimmed = path.trimmed();
    return trimmed.isEmpty() ? trimmed : QDir::fromNativeSeparators(trimmed);
}
}

// El catálogo de la comunidad de Hex en Hugging Face.
const char* const Settings::kDefaultCatalog =
    "https://huggingface.co/hex-community/gemma4-e4b-it-compacto-vision/resolve/main/catalog.json";

QStringList Settings::themes() {
    return kThemes;
}

QStringList Settings::accents() {
    return kAccents;
}

Settings::Settings(QObject* parent)
    : QObject(parent), m_catalogUrl(QString::fromLatin1(kDefaultCatalog)), m_engineManifest(defaultEngineManifest()) {}
Settings::~Settings() = default;

void Settings::open(const QString& file) {
    m_file = std::make_unique<QSettings>(file, QSettings::IniFormat);
    m_runtime = clean(m_file->value(kRuntime).toString());
    m_model = clean(m_file->value(kModel).toString());
    m_context = qMax(0, m_file->value(kContext, 0).toInt());
    m_imageModel = clean(m_file->value(kImageModel).toString());
    m_temperature = m_file->value(kTemperature, -1.0).toDouble();
    m_thinking = qBound(0, m_file->value(kThinking, 0).toInt(), 3);
    m_acceptSafe = m_file->value(kAcceptSafe, false).toBool();
    m_unloadMinutes = m_file->value(kUnload, kDefaultUnloadMinutes).toInt();
    if (!kUnloadChoices.contains(m_unloadMinutes))
        m_unloadMinutes = kDefaultUnloadMinutes;
    m_expertsOnCpu = m_file->value(kExpertsOnCpu, false).toBool();
    m_sidePanelWidth = qBound(300, m_file->value(kSidePanel, 520).toInt(), 4000);
    m_language = m_file->value(kLanguage).toString();
    m_theme = m_file->value(kTheme).toString();
    if (!kThemes.contains(m_theme))
        m_theme = QStringLiteral("graphite");
    m_accent = m_file->value(kAccent).toString();
    if (!kAccents.contains(m_accent))
        m_accent = QStringLiteral("mint");
    m_folder = QDir::toNativeSeparators(QFileInfo(file).absolutePath());
    m_keysFile = QFileInfo(file).absoluteDir().filePath(QStringLiteral("search-keys.ini"));
    m_credentials.clear();
    {
        QSettings keys(m_keysFile, QSettings::IniFormat);
        for (const QString& engine : kEngines)
            if (const QString value = keys.value(engine).toString().trimmed(); !value.isEmpty())
                m_credentials.insert(engine, value);
    }
    m_webAllowed = m_file->value(kWebAllowed, true).toBool();
    m_startWithSystem = m_file->value(kStartWithSystem, true).toBool();
    m_keepInBackground = m_file->value(kKeepInBackground, true).toBool();
    m_agentToolsChosen = m_file->contains(kAgentTools);
    // Como texto: una lista vacía también es una elección.
    m_agentTools = m_file->value(kAgentTools).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    // Cerrar programas colgó del disco hasta el 2026-12-16; ahora cuelga de
    // abrirlos. Sin su tema se descartaría: quien lo tenía puesto se queda con
    // los dos (abrir no cambia nada). Desde entonces nunca se guarda sin él.
    if (m_agentTools.contains(QLatin1String("close_programs")) && !m_agentTools.contains(QLatin1String("open_programs")))
        m_agentTools.append(QStringLiteral("open_programs"));
    // Los observadores cuelgan de los comandos: quien ya los usaba los tiene
    // puestos (crear uno pregunta siempre). Si los quita, se quedan quitados.
    if (m_agentTools.contains(QLatin1String("run_command")) && !m_agentTools.contains(QLatin1String("watchers")) &&
        !m_file->value(kKnowsWatchers, false).toBool())
        m_agentTools.append(QStringLiteral("watchers"));
    m_agentOverrides = QJsonDocument::fromJson(m_file->value(kAgentOverrides).toString().toUtf8()).object();
    m_memoryEnabled = m_file->value(kMemoryEnabled, true).toBool();
    m_lanAccess = m_file->value(kLanAccess, false).toBool();
    m_tailscaleAccess = m_file->value(kTailscaleAccess, false).toBool();
    m_personality.name = m_file->value(kAssistantName).toString().simplified().left(kMaxPersonalityName);
    m_personality.userName = m_file->value(kUserName).toString().simplified().left(kMaxPersonalityName);
    m_personality.tone = m_file->value(kAssistantTone, QStringLiteral("neutral")).toString();
    if (!kTones.contains(m_personality.tone))
        m_personality.tone = QStringLiteral("neutral");
    m_personality.instructions = m_file->value(kAssistantInstructions).toString().left(kMaxInstructions);
    m_modelsFolder = clean(m_file->value(kModelsFolder).toString());
    m_catalogUrl = m_file->value(kCatalog, QString::fromLatin1(kDefaultCatalog)).toString().trimmed();
    m_engineManifest = m_file->value(kEngineManifest, defaultEngineManifest()).toString().trimmed();
    m_searchEngine = m_file->value(kSearchEngine).toString();
    // La clave de Tavily que estaba en los ajustes pasa a su fichero, y con ella
    // se sigue buscando en Tavily.
    if (const QString old = m_file->value(kOldTavilyKey).toString().trimmed(); !old.isEmpty()) {
        if (!m_credentials.contains(QStringLiteral("tavily"))) {
            m_credentials.insert(QStringLiteral("tavily"), old);
            storeCredentials();
        }
        if (m_searchEngine.isEmpty())
            store(kSearchEngine, m_searchEngine = QStringLiteral("tavily"));
        m_file->remove(kOldTavilyKey);
    }
    if (!kEngines.contains(m_searchEngine))
        m_searchEngine = QStringLiteral("duckduckgo");
    m_setupDone = m_file->value(kSetupDone, false).toBool();
    m_setupStep = qBound(0, m_file->value(kSetupStep, 0).toInt(), 3);
    openRemote();
    openStudio();
    // Quien ya usaba Hex antes de que hubiera bienvenida no la ve: ya tiene motor y modelo.
    if (!m_setupDone && configured())
        store(kSetupDone, m_setupDone = true);
    emit engineChanged();
    emit imageModelChanged();
    emit studioChanged();
    emit temperatureChanged();
    emit thinkingChanged();
    emit acceptSafeChanged();
    emit unloadMinutesChanged();
    emit expertsOnCpuChanged();
    emit languageChanged();
    emit themeChanged();
    emit accentChanged();
    emit webAllowedChanged();
    emit startWithSystemChanged();
    emit keepInBackgroundChanged();
    emit memoryEnabledChanged();
    emit lanAccessChanged();
    emit tailscaleAccessChanged();
    emit personalityChanged();
    emit searchChanged();
    emit dataFolderChanged();
    emit modelsChanged();
    emit engineSourceChanged();
    emit setupChanged();
    emit remoteServerChanged();
    emit lendEngineChanged();
}

QString Settings::engineFolder() const {
    return m_folder.isEmpty() ? QString() : QDir::toNativeSeparators(QDir(m_folder).filePath(QStringLiteral("engine")));
}

void Settings::setEngineManifest(const QString& url) {
    const QString value = url.trimmed();
    if (value == m_engineManifest)
        return;
    m_engineManifest = value;
    store(kEngineManifest, value);
    emit engineSourceChanged();
}

QString Settings::modelsFolder() const {
    if (!m_modelsFolder.isEmpty())
        return QDir::toNativeSeparators(m_modelsFolder);
    return m_folder.isEmpty() ? QString() : QDir::toNativeSeparators(QDir(m_folder).filePath(QStringLiteral("models")));
}

void Settings::setModelsFolder(const QString& folder) {
    const QString value = clean(folder);
    if (value == m_modelsFolder)
        return;
    m_modelsFolder = value;
    store(kModelsFolder, value);
    emit modelsChanged();
}

void Settings::setCatalogUrl(const QString& url) {
    const QString value = url.trimmed();
    if (value == m_catalogUrl)
        return;
    m_catalogUrl = value;
    store(kCatalog, value);
    emit modelsChanged();
}

QStringList Settings::engineArguments() const {
    return {QStringLiteral("--ctx"), m_context > 0 ? QString::number(m_context) : QStringLiteral("auto")};
}

void Settings::setEngine(const QString& runtimePath, const QString& modelPath, int contextTokens) {
    const QString runtime = clean(runtimePath), model = clean(modelPath);
    const int context = qMax(0, contextTokens);
    // Se escribe siempre: lo que venía de la línea de comandos queda guardado
    // cuando la persona lo acepta en la pantalla de ajustes.
    store(kRuntime, runtime);
    store(kModel, model);
    store(kContext, context);
    if (runtime == m_runtime && model == m_model && context == m_context)
        return;
    m_runtime = runtime;
    m_model = model;
    m_context = context;
    emit engineChanged();
}

void Settings::overrideEngine(const QString& runtimePath, const QString& modelPath, int contextTokens) {
    m_runtime = clean(runtimePath);
    m_model = clean(modelPath);
    m_context = qMax(0, contextTokens);
    emit engineChanged();
}

void Settings::setImageModelPath(const QString& path) {
    const QString value = clean(path);
    if (value == m_imageModel)
        return;
    m_imageModel = value;
    store(kImageModel, value);
    emit imageModelChanged();
}

void Settings::setAcceptSafe(bool on) {
    if (on == m_acceptSafe)
        return;
    m_acceptSafe = on;
    store(kAcceptSafe, on);
    emit acceptSafeChanged();
}

void Settings::setThinking(int level) {
    level = qBound(0, level, 3);
    if (level == m_thinking)
        return;
    m_thinking = level;
    store(kThinking, level);
    emit thinkingChanged();
}

void Settings::setSidePanelWidth(int width) {
    width = qBound(300, width, 4000);
    if (width == m_sidePanelWidth)
        return;
    m_sidePanelWidth = width;
    store(kSidePanel, width);
    emit sidePanelWidthChanged();
}

void Settings::setExpertsOnCpu(bool on) {
    if (on == m_expertsOnCpu)
        return;
    m_expertsOnCpu = on;
    store(kExpertsOnCpu, on);
    emit expertsOnCpuChanged();
}

void Settings::setUnloadMinutes(int minutes) {
    if (!kUnloadChoices.contains(minutes) || minutes == m_unloadMinutes)
        return;
    m_unloadMinutes = minutes;
    store(kUnload, minutes);
    emit unloadMinutesChanged();
}

void Settings::setTemperature(double temperature) {
    // Fuera de rango o ilegible: la del motor.
    const double value = temperature >= 0 && temperature <= 2 ? temperature : -1;
    if (value == m_temperature)
        return;
    m_temperature = value;
    store(kTemperature, value);
    emit temperatureChanged();
}

void Settings::setLanguage(const QString& language) {
    if (language == m_language)
        return;
    m_language = language;
    store(kLanguage, language);
    emit languageChanged();
}

void Settings::setTheme(const QString& theme) {
    if (!kThemes.contains(theme) || theme == m_theme)
        return;
    m_theme = theme;
    store(kTheme, theme);
    emit themeChanged();
}

void Settings::setAccent(const QString& accent) {
    if (!kAccents.contains(accent) || accent == m_accent)
        return;
    m_accent = accent;
    store(kAccent, accent);
    emit accentChanged();
}

void Settings::setAgentTools(const QStringList& tools) {
    if (m_agentToolsChosen && tools == m_agentTools)
        return;
    m_agentToolsChosen = true;
    m_agentTools = tools;
    store(kAgentTools, tools.join(QLatin1Char(',')));
    store(kKnowsWatchers, true);
}

void Settings::forgetAgentTools() {
    m_agentToolsChosen = false;
    m_agentTools.clear();
    if (m_file)
        m_file->remove(kAgentTools);
}

QJsonObject Settings::agentOverride(const QString& modelPath) const {
    return m_agentOverrides.value(QFileInfo(modelPath).fileName()).toObject();
}

void Settings::setAgentOverride(const QString& modelPath, const QString& key, const QVariant& value) {
    const QString file = QFileInfo(modelPath).fileName();
    if (file.isEmpty() || key.isEmpty())
        return;
    QJsonObject block = m_agentOverrides.value(file).toObject();
    // QVariant() es quitarla; un null de QML llega como QVariant de tipo nullptr.
    if (!value.isValid())
        block.remove(key);
    else
        block.insert(key, QJsonValue::fromVariant(value));
    if (block == m_agentOverrides.value(file).toObject())
        return;
    if (block.isEmpty())
        m_agentOverrides.remove(file);
    else
        m_agentOverrides.insert(file, block);
    storeAgentOverrides();
}

void Settings::forgetAgentOverride(const QString& modelPath) {
    const QString file = QFileInfo(modelPath).fileName();
    if (!m_agentOverrides.contains(file))
        return;
    m_agentOverrides.remove(file);
    storeAgentOverrides();
}

void Settings::storeAgentOverrides() {
    store(kAgentOverrides, QString::fromUtf8(QJsonDocument(m_agentOverrides).toJson(QJsonDocument::Compact)));
    emit agentOverridesChanged();
}

void Settings::setWebAllowed(bool allowed) {
    if (allowed == m_webAllowed)
        return;
    m_webAllowed = allowed;
    store(kWebAllowed, allowed);
    emit webAllowedChanged();
}

void Settings::setStartWithSystem(bool on) {
    if (on == m_startWithSystem)
        return;
    m_startWithSystem = on;
    store(kStartWithSystem, on);
    emit startWithSystemChanged();
}

void Settings::setKeepInBackground(bool on) {
    if (on == m_keepInBackground)
        return;
    m_keepInBackground = on;
    store(kKeepInBackground, on);
    emit keepInBackgroundChanged();
}

void Settings::setTailscaleAccess(bool enabled) {
    if (enabled == m_tailscaleAccess)
        return;
    m_tailscaleAccess = enabled;
    store(kTailscaleAccess, enabled);
    emit tailscaleAccessChanged();
}

void Settings::setLanAccess(bool enabled) {
    if (enabled == m_lanAccess)
        return;
    m_lanAccess = enabled;
    store(kLanAccess, enabled);
    emit lanAccessChanged();
}

void Settings::setSetupDone(bool done) {
    if (done == m_setupDone)
        return;
    m_setupDone = done;
    store(kSetupDone, done);
    emit setupChanged();
}

void Settings::setSetupStep(int step) {
    step = qBound(0, step, 3);
    if (step == m_setupStep)
        return;
    m_setupStep = step;
    store(kSetupStep, step);
    emit setupChanged();
}

void Settings::setMemoryEnabled(bool enabled) {
    if (enabled == m_memoryEnabled)
        return;
    m_memoryEnabled = enabled;
    store(kMemoryEnabled, enabled);
    emit memoryEnabledChanged();
}

void Settings::setAssistantName(const QString& name) {
    const QString clean = name.simplified().left(kMaxPersonalityName);
    if (clean == m_personality.name)
        return;
    m_personality.name = clean;
    store(kAssistantName, clean);
    emit personalityChanged();
}

void Settings::setUserName(const QString& name) {
    const QString clean = name.simplified().left(kMaxPersonalityName);
    if (clean == m_personality.userName)
        return;
    m_personality.userName = clean;
    store(kUserName, clean);
    emit personalityChanged();
}

void Settings::setAssistantTone(const QString& tone) {
    if (!kTones.contains(tone) || tone == m_personality.tone)
        return;
    m_personality.tone = tone;
    store(kAssistantTone, tone);
    emit personalityChanged();
}

void Settings::setAssistantInstructions(const QString& text) {
    const QString clean = text.left(kMaxInstructions);
    if (clean == m_personality.instructions)
        return;
    m_personality.instructions = clean;
    store(kAssistantInstructions, clean);
    emit personalityChanged();
}

void Settings::setSearchEngine(const QString& engine) {
    if (!kEngines.contains(engine) || engine == m_searchEngine)
        return;
    m_searchEngine = engine;
    store(kSearchEngine, engine);
    emit searchChanged();
}

QString Settings::activeSearchEngine() const {
    return m_credentials.contains(m_searchEngine) ? m_searchEngine : QStringLiteral("duckduckgo");
}

QString Settings::setSearchCredential(const QString& engine, const QString& credential) {
    if (!kNames.contains(engine))
        return tr("Unknown search engine.");
    const QString clean = credential.trimmed();
    if (clean.isEmpty()) {
        if (m_credentials.remove(engine) == 0)
            return {};
    } else if (engine == QLatin1String("searxng")) {
        const QUrl url(clean);
        if (!url.isValid() || url.host().isEmpty()
            || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")))
            return tr("That is not a server address: it should look like https://searx.example.org or "
                      "http://192.168.1.20:8888.");
        m_credentials.insert(engine, clean);
    } else {
        // Sin espacios ni caracteres de control: una clave pegada con un salto de
        // línea rompería la cabecera en la que viaja.
        static const QRegularExpression shape(QStringLiteral("^[\\x21-\\x7e]{8,512}$"));
        if (!shape.match(clean).hasMatch())
            return tr("That does not look like a key: between 8 and 512 characters, without spaces.");
        const QString prefix = kPrefixes.value(engine);
        if (!prefix.isEmpty() && !clean.startsWith(prefix))
            return tr("That does not look like a %1 key: theirs start with “%2”. It was not saved.")
                .arg(kNames.value(engine), prefix);
        m_credentials.insert(engine, clean);
    }
    storeCredentials();
    emit searchChanged();
    return {};
}

QString Settings::searchCredentialHint(const QString& engine) const {
    const QString value = m_credentials.value(engine);
    if (value.isEmpty() || engine == QLatin1String("searxng"))
        return value;
    return QStringLiteral("…") + value.right(4);
}

void Settings::testSearch(const QString& engine) {
    if (engine != QLatin1String("duckduckgo") && !m_credentials.contains(engine)) {
        emit searchTested(engine, 0, tr("There is nothing saved for it yet."));
        return;
    }
    emit searchTestRequested(engine, m_credentials.value(engine));
}

void Settings::reportSearchTest(const QString& engine, int results, const QString& error) {
    emit searchTested(engine, results, error);
}

void Settings::storeCredentials() {
    if (m_keysFile.isEmpty())
        return;
    {
        QSettings keys(m_keysFile, QSettings::IniFormat);
        keys.clear();
        for (auto it = m_credentials.cbegin(); it != m_credentials.cend(); ++it)
            keys.setValue(it.key(), it.value());
    }
    // Solo la persona: en Linux, nadie más puede leerlo.
    QFile::setPermissions(m_keysFile, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

QString Settings::localPath(const QUrl& url) {
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

void Settings::store(const QString& key, const QVariant& value) {
    if (m_file)
        m_file->setValue(key, value);
}

}
