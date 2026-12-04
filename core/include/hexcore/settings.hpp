#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include <memory>

class QSettings;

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
    Q_PROPERTY(double temperature READ temperature WRITE setTemperature NOTIFY temperatureChanged)
    Q_PROPERTY(int thinking READ thinking WRITE setThinking NOTIFY thinkingChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QString tavilyKey READ tavilyKey WRITE setTavilyKey NOTIFY tavilyKeyChanged)
    Q_PROPERTY(QString dataFolder READ dataFolder NOTIFY dataFolderChanged)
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
    QStringList engineArguments() const;

    // Motor, modelo y contexto cambian juntos: cualquiera de ellos obliga a
    // recargar el modelo, y `engineChanged` se emite una sola vez.
    Q_INVOKABLE void setEngine(const QString& runtimePath, const QString& modelPath, int contextTokens);
    // Lo mismo, solo para esta ejecución: no se escribe en el fichero (lo que se
    // da por línea de comandos). Un `setEngine` posterior sí lo guarda.
    void overrideEngine(const QString& runtimePath, const QString& modelPath, int contextTokens);

    // Temperatura de muestreo; negativa: la que tenga el motor por defecto.
    double temperature() const { return m_temperature; }
    void setTemperature(double temperature);

    // Cuánto se deja pensar al modelo antes de contestar: 0 nada, 1 poco,
    // 2 medio, 3 mucho. Solo cuenta con un modelo que piense.
    int thinking() const { return m_thinking; }
    void setThinking(int level);

    // Idioma de la interfaz: "en", "es" o vacío para el del sistema.
    QString language() const { return m_language; }
    void setLanguage(const QString& language);

    // La clave de Tavily de la persona, para buscar con él en vez de con
    // DuckDuckGo. Vacía: sin clave. Se guarda tal cual en el fichero de ajustes.
    QString tavilyKey() const { return m_tavilyKey; }
    void setTavilyKey(const QString& key);

    // La carpeta donde está el fichero de ajustes, para enseñarla; vacía si no
    // se guarda nada.
    QString dataFolder() const { return m_folder; }

    // La ruta de un fichero elegido en un diálogo, que llega como URL.
    Q_INVOKABLE static QString localPath(const QUrl& url);

signals:
    void engineChanged();
    void temperatureChanged();
    void thinkingChanged();
    void languageChanged();
    void tavilyKeyChanged();
    void dataFolderChanged();

private:
    void store(const QString& key, const QVariant& value);

    std::unique_ptr<QSettings> m_file;
    QString m_runtime;
    QString m_model;
    int m_context = 0;
    double m_temperature = -1;
    int m_thinking = 0;
    QString m_language;
    QString m_tavilyKey;
    QString m_folder;
};

}
