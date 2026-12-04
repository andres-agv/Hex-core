#include "hexcore/settings.hpp"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace hexcore {

namespace {
const QLatin1String kRuntime("engine/runtime");
const QLatin1String kModel("engine/model");
const QLatin1String kContext("engine/context");
const QLatin1String kTemperature("chat/temperature");
const QLatin1String kThinking("chat/thinking");
const QLatin1String kLanguage("interface/language");
const QLatin1String kTavilyKey("web/tavily_key");

QString clean(const QString& path) {
    const QString trimmed = path.trimmed();
    return trimmed.isEmpty() ? trimmed : QDir::fromNativeSeparators(trimmed);
}
}

Settings::Settings(QObject* parent) : QObject(parent) {}
Settings::~Settings() = default;

void Settings::open(const QString& file) {
    m_file = std::make_unique<QSettings>(file, QSettings::IniFormat);
    m_runtime = clean(m_file->value(kRuntime).toString());
    m_model = clean(m_file->value(kModel).toString());
    m_context = qMax(0, m_file->value(kContext, 0).toInt());
    m_temperature = m_file->value(kTemperature, -1.0).toDouble();
    m_thinking = qBound(0, m_file->value(kThinking, 0).toInt(), 3);
    m_language = m_file->value(kLanguage).toString();
    m_tavilyKey = m_file->value(kTavilyKey).toString().trimmed();
    m_folder = QDir::toNativeSeparators(QFileInfo(file).absolutePath());
    emit engineChanged();
    emit temperatureChanged();
    emit thinkingChanged();
    emit languageChanged();
    emit tavilyKeyChanged();
    emit dataFolderChanged();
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

void Settings::setThinking(int level) {
    level = qBound(0, level, 3);
    if (level == m_thinking)
        return;
    m_thinking = level;
    store(kThinking, level);
    emit thinkingChanged();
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

void Settings::setTavilyKey(const QString& key) {
    const QString clean = key.trimmed();
    if (clean == m_tavilyKey)
        return;
    m_tavilyKey = clean;
    store(kTavilyKey, clean);
    emit tavilyKeyChanged();
}

QString Settings::localPath(const QUrl& url) {
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

void Settings::store(const QString& key, const QVariant& value) {
    if (m_file)
        m_file->setValue(key, value);
}

}
