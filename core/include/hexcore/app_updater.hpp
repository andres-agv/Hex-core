#pragma once

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

#include <functional>

class QNetworkReply;

namespace hexcore {

class FileDownload;

// Una versión publicada de Hex: su instalador.
struct AppRelease {
    QString version;
    QString platform;      // «windows-x64» o «linux-x64»
    QString notesEn;
    QString notesEs;
    QString installer;     // nombre del fichero, sin carpetas: un .exe en Windows, un .AppImage en Linux
    qint64 size = 0;
    QByteArray sha256;     // en hexadecimal, minúsculas
    QUrl url;
};

// El manifiesto que se lee de entrada en esta plataforma (vacío si no hay
// instalador para ella).
QString defaultAppManifest();

// Lee un manifiesto «hex-app» versión 1. La dirección del instalador puede ser
// relativa al manifiesto (`base`). Si no vale, o es de otra plataforma,
// devuelve una versión vacía y dice por qué en `error`.
AppRelease parseAppManifest(const QByteArray& json, const QUrl& base, const QString& platform, QString* error);

// `a` es una versión más nueva que `b` («0.10.0» > «0.9.1»).
bool newerVersion(const QString& a, const QString& b);

// Pone el AppImage `downloaded` en el sitio de `target` (el que está en marcha):
// lo copia junto a él con permiso de ejecución y lo cambia de un golpe, así que
// `target` nunca queda a medias. El Hex en marcha sigue con el viejo hasta que
// se cierra. Si no se puede, dice por qué y `target` no cambia.
bool replaceAppImage(const QString& downloaded, const QString& target, QString* error);

// Actualizar Hex: mira si hay una versión más nueva publicada, baja su
// instalador (con `FileDownload`: reanuda y se comprueba) y, cuando la persona
// lo pide, lo lanza y Hex se cierra para que el instalador pueda reemplazarlo.
//
// Si este Hex se instaló con el instalador (hay `unins000.exe` junto al
// ejecutable), el instalador nuevo va en silencio, sin preguntas, y vuelve a
// abrir Hex al acabar. Si es una copia suelta (el zip, una compilación), se abre
// el instalador normal y la copia suelta no se toca.
//
// En Linux Hex se reparte como AppImage. Si este Hex es uno (`APPIMAGE`), el
// nuevo ocupa su sitio y se abre cuando este se ha cerrado. Si no (una
// compilación), se abre el AppImage nuevo desde la carpeta de actualizaciones.
class AppUpdater : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    // «idle», «loading», «ready» o «error».
    Q_PROPERTY(QString manifestState READ manifestState NOTIFY changed)
    Q_PROPERTY(QString manifestError READ manifestError NOTIFY changed)
    // La versión publicada: {version, size, notesEn, notesEs}; vacío si no se sabe.
    Q_PROPERTY(QVariantMap available READ available NOTIFY changed)
    // Hay publicada una versión más nueva que esta.
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)
    // «idle», «verifying», «downloading», «paused», «failed» o «ready» (bajado y
    // comprobado, listo para instalar).
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Lo bajado va con su propio aviso: mientras baja cambia sin parar, y con
    // `changed` se rehacía todo lo que mira cualquier otra propiedad.
    Q_PROPERTY(qint64 received READ received NOTIFY progressChanged)
    Q_PROPERTY(qint64 total READ total NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Este Hex se instaló con el instalador, o es un AppImage: se actualiza solo.
    Q_PROPERTY(bool installed READ installed CONSTANT)
public:
    explicit AppUpdater(QObject* parent = nullptr);
    ~AppUpdater() override;

    QString currentVersion() const { return m_current; }
    QString manifestState() const { return m_manifestState; }
    QString manifestError() const { return m_manifestError; }
    QVariantMap available() const;
    bool updateAvailable() const;
    QString state() const { return m_state; }
    qint64 received() const;
    qint64 total() const { return m_release.size; }
    QString error() const { return m_error; }
    bool installed() const { return m_installed; }

    // Dónde se guardan los instaladores bajados. Una descarga en marcha se para.
    void setFolder(const QString& folder);
    QString folder() const { return m_folder; }
    void setManifestUrl(const QUrl& url);

    // Vuelve a pedir el manifiesto.
    Q_INVOKABLE void check();
    // Baja el instalador de la versión publicada (o sigue con él).
    Q_INVOKABLE void download();
    // Para la descarga; lo bajado se guarda para seguir.
    Q_INVOKABLE void pause();
    // Lanza el instalador bajado y pide cerrar Hex (`quitRequested`).
    Q_INVOKABLE void installNow();

    // Solo para las pruebas: la versión de este Hex, la carpeta del programa
    // (donde se busca `unins000.exe`), cómo se lanza el instalador y cada
    // cuánto, como poco, se avisa del progreso.
    void setCurrentVersion(const QString& version) { m_current = version; }
    void setAppFolder(const QString& folder);
    void setLauncher(std::function<bool(const QString&, const QStringList&)> launcher) { m_launcher = std::move(launcher); }
    // El AppImage que está en marcha (en Linux sale de `APPIMAGE`); vacío si no lo es.
    void setAppImage(const QString& path);
    void setProgressInterval(int ms) { m_progressMs = ms; }

    // Lo que se le pasa al instalador al actualizar una copia instalada.
    static QStringList silentArguments();

signals:
    void changed();
    void progressChanged();
    // El instalador está en marcha: Hex debe cerrarse para que pueda reemplazarlo.
    void quitRequested();

private:
    QString installerPath() const;
    bool openAppImage(const QString& path);
    void stopDownload();
    void notify(bool force = false);

    QNetworkAccessManager m_network;
    QString m_current;
    QString m_folder;
    QUrl m_manifestUrl;
    QString m_manifestState = QStringLiteral("idle");
    QString m_manifestError;
    QNetworkReply* m_manifestReply = nullptr;
    AppRelease m_release;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    bool m_installed = false;
    QString m_appImage;
    FileDownload* m_download = nullptr;
    qint64 m_doneBytes = 0;
    bool installerIntact() const;
    std::function<bool(const QString&, const QStringList&)> m_launcher;
    qint64 m_lastNotify = 0;
    int m_progressMs = 200;
    bool m_notifyPending = false;
};

}
