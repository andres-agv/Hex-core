#pragma once

#include <QByteArray>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QVariantMap>

#include <memory>

class QNetworkReply;

namespace hexcore {

class FileDownload;

// Una versión publicada del motor: sus ficheros y cuál de ellos se lanza.
struct EngineFile {
    QString name;          // sin carpetas
    qint64 size = 0;
    QByteArray sha256;     // en hexadecimal, minúsculas
    QUrl url;
};

struct EngineRelease {
    QString version;
    QString commit;
    QString platform;      // «windows-x64», «linux-x64»
    QString runtime;       // el ejecutable, uno de `files`
    QString minDriver;
    QString notesEn;
    QString notesEs;
    QList<EngineFile> files;
    qint64 totalSize() const;
};

// La plataforma de este equipo, como la nombran los manifiestos.
QString enginePlatform();
// El manifiesto que se lee de entrada en esta plataforma (vacío si no hay).
QString defaultEngineManifest();

// Lee un manifiesto «hex-engine» versión 1. Las direcciones relativas se
// resuelven contra `base`. Si no vale, o es de otra plataforma, devuelve una
// versión vacía y dice por qué en `error`.
EngineRelease parseEngineManifest(const QByteArray& json, const QUrl& base, const QString& platform, QString* error);

// El motor Héctor de este equipo: el que hay instalado y el último publicado.
//
// Cada versión se instala en su carpeta (`<carpeta>/<versión>/`): se bajan sus
// ficheros (con `FileDownload`: reanudan y se comprueban) y, cuando están todos,
// se escribe `engine.json` con la versión. Sin ese fichero la carpeta no cuenta
// como instalada, así que una instalación a medias nunca se usa. Instalar lo
// pide siempre la persona; sin Internet, el motor instalado sigue igual.
//
// Las versiones viejas no se quedan para siempre (cada una son cientos de
// megas): `removeOldVersions` quita las instaladas que no son la más nueva ni
// la que se está usando. Solo carpetas con su `engine.json`: la carpeta de los
// motores la elige la persona y puede tener otras cosas.
class EngineManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    // «idle», «loading», «ready» o «error».
    Q_PROPERTY(QString manifestState READ manifestState NOTIFY changed)
    Q_PROPERTY(QString manifestError READ manifestError NOTIFY changed)
    // La versión publicada: {version, size, notesEn, notesEs, minDriver}; vacío si no se sabe.
    Q_PROPERTY(QVariantMap available READ available NOTIFY changed)
    Q_PROPERTY(QString installedVersion READ installedVersion NOTIFY changed)
    // La ruta del ejecutable del motor instalado más nuevo.
    Q_PROPERTY(QString installedRuntime READ installedRuntime NOTIFY changed)
    // «idle», «verifying», «downloading», «paused», «failed» o «installed».
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Lo bajado va con su propio aviso: mientras baja cambia sin parar, y con
    // `changed` se rehacía todo lo que mira cualquier otra propiedad.
    Q_PROPERTY(qint64 received READ received NOTIFY progressChanged)
    Q_PROPERTY(qint64 total READ total NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Hay publicada una versión distinta de la instalada (o no hay ninguna instalada).
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
public:
    explicit EngineManager(QObject* parent = nullptr);
    ~EngineManager() override;

    QString folder() const { return m_folder; }
    // Dónde se instalan los motores. Una descarga en marcha se para.
    void setFolder(const QString& folder);
    void setManifestUrl(const QUrl& url);

    QString manifestState() const { return m_manifestState; }
    QString manifestError() const { return m_manifestError; }
    QVariantMap available() const;
    QString installedVersion() const { return m_installedVersion; }
    QString installedRuntime() const { return m_installedRuntime; }
    QString state() const { return m_state; }
    qint64 received() const;
    qint64 total() const { return m_release.totalSize(); }
    QString error() const { return m_error; }
    bool updateAvailable() const;

    // El motor instalado es anterior a esa versión; false sin ninguno instalado.
    Q_INVOKABLE bool olderThan(const QString& version) const;

    // Vuelve a pedir el manifiesto.
    Q_INVOKABLE void check();
    // Baja e instala la versión publicada (o sigue con ella).
    Q_INVOKABLE void install();
    // Para la descarga; lo bajado se guarda para seguir.
    Q_INVOKABLE void pause();
    // Mira qué hay instalado en la carpeta.
    Q_INVOKABLE void refreshInstalled();

    // Las carpetas de las versiones instaladas que sobran: todas menos la más
    // nueva y las de los ejecutables de `keep` (el motor en uso).
    QStringList oldVersionFolders(const QStringList& keep) const;
    // Las quita, en segundo plano. Lo que no se deje borrar (un motor aún en
    // marcha) conserva su marca y se vuelve a intentar la próxima vez.
    void removeOldVersions(const QStringList& keep);
    // Espera a que acabe de quitarlas (las pruebas, y al cerrar).
    void waitForRemovals();

    // Solo para las pruebas: cada cuánto, como poco, se avisa del progreso.
    void setProgressInterval(int ms) { m_progressMs = ms; }

signals:
    void changed();
    void progressChanged();
    // Una versión acabó de instalarse; `runtime` es la ruta de su ejecutable.
    void installed(const QString& version, const QString& runtime);

private:
    QString versionFolder(const QString& version) const;
    void nextFile();
    void stopDownload();
    void notify(bool force = false);

    QNetworkAccessManager m_network;
    QString m_folder;
    QUrl m_manifestUrl;
    QString m_manifestState = QStringLiteral("idle");
    QString m_manifestError;
    QNetworkReply* m_manifestReply = nullptr;
    EngineRelease m_release;
    QString m_installedVersion;
    QString m_installedRuntime;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    int m_fileIndex = 0;
    qint64 m_doneBytes = 0;     // lo de los ficheros ya terminados
    FileDownload* m_download = nullptr;
    qint64 m_lastNotify = 0;
    int m_progressMs = 200;
    bool m_notifyPending = false;
    QThreadPool m_removals;
};

}
