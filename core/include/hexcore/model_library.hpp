#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>

#include <memory>

#include "hexcore/agent_profile.hpp"
#include "hexcore/file_download.hpp"

class QNetworkReply;

namespace hexcore {

// Una variante de un modelo: el mismo modelo cuantizado de una manera, en su
// propio fichero `.hnf`. Un modelo del catálogo sin `variants` tiene una sola,
// sin `id`, hecha con los datos del propio modelo.
struct CatalogVariant {
    QString id;             // único dentro del modelo; vacío en la variante implícita
    QString nameEn;
    QString nameEs;
    QString quantization;   // la etiqueta corta, ya abreviada (`shortQuantization`)
    QString recipe;         // las opciones del conversor, ya abreviadas
    double vramGb = 0;      // la VRAM para la que está hecha, si lo dice
    double memoryGb = 0;    // lo que pide para cargar, si lo dice
    QString minEngine;      // versión mínima del motor, si la pide
    QString file;           // nombre del .hnf, sin carpetas
    qint64 size = 0;
    QByteArray sha256;      // en hexadecimal, minúsculas
    QUrl url;
};

// Un modelo del catálogo: qué es y sus variantes (al menos una).
struct CatalogModel {
    QString id;
    // «text» (los de `models`, para conversar), «image» (los de `image_models`)
    // o «video» (los de `video_models`). Uno de imagen o de video nunca se carga
    // como modelo de chat.
    QString kind = QStringLiteral("text");
    QString name;
    QString family;
    QString aboutEn;
    QString aboutEs;
    QString parameters;     // «4B», «12B»…: tal cual lo pone el catálogo
    bool vision = false;
    bool tools = false;
    bool thinking = false;
    // `image_chat: false`: no conviene para pedirle imágenes (se lía con la
    // herramienta). Si el catálogo no lo dice, vale.
    bool imageChat = true;
    // Lo que pide en el modo agente (bloque `agent`); vacío si no dice nada.
    AgentProfile agent;
    QList<CatalogVariant> variants;
};

// La clave con la que se baja, pausa o tira una variante: el id del modelo y,
// si la variante tiene id, «modelo/variante».
QString variantKey(const CatalogModel& model, const CatalogVariant& variant);

// Los escalones del conversor como se le enseñan a la persona: hq8, hq5, hq4.
// «hq8k» es hq8 (la k sobra) y en «hq44» o «hq54» la segunda cifra es la
// versión del formato, así que quedan hq4 y hq5.
QString shortQuantization(const QString& text);

// La variante que conviene con esa VRAM (en bytes): la hecha para más VRAM
// que quepa (con medio GB de holgura, porque las tarjetas anuncian algo menos
// de lo que dicen). `fits` dice si cabe alguna; si ninguna cabe, la que pide
// menos. Sin VRAM conocida o sin variantes que digan la suya, -1.
int recommendedVariant(const CatalogModel& model, qint64 vramBytes, bool* fits = nullptr);

// Lee un catálogo (JSON, formato «hex-catalog» versión 1): los modelos de
// texto de `models` y, detrás, los de imagen de `image_models` y los de video
// de `video_models`, listas hermanas con los mismos campos que los Hex-core de
// antes no leen (por eso no cambia la versión). Ids y ficheros no se repiten entre ellas. Las entradas mal
// hechas se saltan y se cuentan en `skipped`; una variante mal hecha se salta
// sola y el modelo se queda si le queda alguna. Las direcciones relativas se
// resuelven contra `base`, la del propio catálogo, así que en un repositorio
// de Hugging Face basta con poner el nombre del fichero. Si el catálogo entero
// no vale, devuelve vacío y dice por qué en `error`.
QList<CatalogModel> parseCatalog(const QByteArray& json, const QUrl& base, QString* error, int* skipped = nullptr);

// Un nombre de fichero aceptable para un modelo: sin carpetas, sin «..», y
// acabado en .hnf.
bool isModelFileName(const QString& name);

// Los modelos de la persona: el catálogo publicado, los `.hnf` que hay en la
// carpeta de modelos y las descargas.
//
// Bajar un modelo lo pide siempre la persona. Se baja a `<fichero>.part` en la
// carpeta de modelos; si se corta (sin red, cerrando la aplicación, con
// Pausa), al reanudar sigue desde donde se quedó. Al acabar se comprueban el
// tamaño y la huella SHA-256 del catálogo, y solo entonces se le quita el
// `.part`. Sin Internet todo lo demás sigue igual: solo falla el catálogo.
class ModelLibrary : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QString catalogUrl READ catalogUrl NOTIFY catalogChanged)
    // «idle» (sin pedir), «loading», «ready» o «error».
    Q_PROPERTY(QString catalogState READ catalogState NOTIFY catalogChanged)
    Q_PROPERTY(QString catalogError READ catalogError NOTIFY catalogChanged)
    // Cada modelo del catálogo con sus variantes y su estado aquí: ver `catalog`.
    Q_PROPERTY(QVariantList catalog READ catalog NOTIFY catalogChanged)
    // Lo que lleva bajado (o comprobado) cada variante con una descarga en
    // marcha, por su `key`. Va aparte del catálogo: mientras baja cambia cada
    // pocos cientos de milisegundos, y avisar con `catalogChanged` rehacía
    // todas las tarjetas, mandaba el estado al móvil y volvía a poner el
    // perfil del agente en cada aviso. Del catálogo, `received` solo es
    // exacto cuando la variante cambia de estado; mientras baja, mirar aquí.
    Q_PROPERTY(QVariantMap progress READ progress NOTIFY progressChanged)
    // La tarjeta gráfica de este equipo, si se sabe: nombre y VRAM en GB (0 si no).
    Q_PROPERTY(QString gpuName READ gpuName NOTIFY gpuChanged)
    Q_PROPERTY(double vramGb READ vramGb NOTIFY gpuChanged)
    // Los .hnf de la carpeta: {file, path, size, catalogName, variantEn,
    // variantEs, kind}; `kind` es «text», «image», «video» o vacío si no está en el catálogo.
    Q_PROPERTY(QVariantList installed READ installed NOTIFY installedChanged)
public:
    explicit ModelLibrary(QObject* parent = nullptr);
    ~ModelLibrary() override;

    QString folder() const { return m_folder; }
    // Cambia la carpeta de modelos. Las descargas en marcha se paran.
    void setFolder(const QString& folder);
    QString catalogUrl() const { return m_catalogUrl.toString(); }
    void setCatalogUrl(const QUrl& url);

    // La tarjeta con la que se recomiendan variantes.
    void setGpu(const QString& name, qint64 vramBytes);
    QString gpuName() const { return m_gpuName; }
    double vramGb() const { return double(m_vramBytes) / (1024.0 * 1024 * 1024); }

    QString catalogState() const { return m_catalogState; }
    QString catalogError() const { return m_catalogError; }
    // Cada entrada: los datos del modelo; `variants`, cada una con sus datos,
    // `key`, `state` («available», «downloading», «verifying», «paused»,
    // «installed», «failed»), `received`, `error` y `recommended`; `fits` (si
    // alguna cabe en la VRAM conocida) y `preferred`, la clave de la variante que
    // enseñar de entrada (la que se está bajando o ya está, si no la recomendada,
    // si no la primera).
    QVariantList catalog() const;
    QVariantList installed() const { return m_installed; }

    // Vuelve a pedir el catálogo.
    Q_INVOKABLE void refreshCatalog();
    // Vuelve a mirar qué .hnf hay en la carpeta.
    Q_INVOKABLE void refreshInstalled();
    // Baja (o sigue bajando) esa variante del catálogo (por su clave, `variantKey`).
    Q_INVOKABLE void download(const QString& key);
    // Para la descarga y guarda lo bajado para seguir luego.
    Q_INVOKABLE void pause(const QString& key);
    // Para la descarga y tira lo bajado.
    Q_INVOKABLE void discard(const QString& key);
    // Borra un modelo de la carpeta. Devuelve vacío si se borró y, si no, por qué.
    Q_INVOKABLE QString remove(const QString& file);
    // La ruta completa de un fichero de la carpeta.
    Q_INVOKABLE QString pathOf(const QString& file) const;
    // Qué es el modelo de esa ruta según el catálogo, por el nombre del fichero:
    // «text», «image», «video» o vacío si el catálogo no lo tiene.
    Q_INVOKABLE QString kindOf(const QString& path) const;
    // Si se puede cargar para conversar: todos menos los que el catálogo tiene
    // como de imagen o de video.
    Q_INVOKABLE bool converses(const QString& path) const;
    // Si el modelo de chat de esa ruta sirve para pedirle imágenes: false solo si
    // el catálogo lo marca con `image_chat: false`.
    Q_INVOKABLE bool imageChatOf(const QString& path) const;
    // Lo que pide en el modo agente el modelo de esa ruta; sin perfil si el catálogo
    // no lo tiene o no dice nada.
    AgentProfile agentProfileOf(const QString& path) const;

    // Solo para las pruebas: cada cuánto, como poco, se avisa del progreso.
    void setProgressInterval(int ms) { m_progressMs = ms; }
    QVariantMap progress() const;

signals:
    void folderChanged();
    void catalogChanged();
    void progressChanged();
    void installedChanged();
    void gpuChanged();
    // Una variante (por su clave) acabó de bajarse y ya está en la carpeta.
    void downloaded(const QString& key, const QString& path);

private:
    // El último catálogo bueno, guardado en la carpeta de los modelos: con él
    // los modelos tienen su nombre y su tipo mientras llega el nuevo, o si no
    // llega (sin Internet).
    QString cachePath() const;
    void loadCachedCatalog();
    void saveCachedCatalog(const QByteArray& body, const QUrl& base) const;

    // Una descarga pedida. Bajar, seguir donde se quedó y comprobar la huella
    // es de `FileDownload`; aquí, a qué variante corresponde y cómo se enseña.
    struct Job {
        QString key;
        // La variante como era al empezar: si el catálogo cambia a media
        // descarga (se refresca, falla, ya no la trae), se acaba con esta.
        CatalogVariant variant;
        // Vacío si no llegó a empezar (la carpeta no vale, no hay sitio):
        // entonces el porqué está en `error`.
        std::unique_ptr<FileDownload> download;
        QString error;
        QString seen;        // el último estado que se avisó
        // Como en `catalog`: lo bajado que se guarda tras un fallo es «paused».
        QString state() const;
        qint64 received() const { return download ? download->received() : 0; }
        QString why() const { return download ? download->error() : error; }
    };

    const CatalogVariant* find(const QString& key) const;
    // El modelo del catálogo que trae el fichero de esa ruta, o nulo.
    const CatalogModel* modelOf(const QString& path) const;
    QString partPath(const CatalogVariant& variant) const;
    void changed(bool force = false);

    QNetworkAccessManager m_network;
    QString m_folder;
    QUrl m_catalogUrl;
    QString m_catalogState = QStringLiteral("idle");
    QString m_catalogError;
    QList<CatalogModel> m_models;
    QNetworkReply* m_catalogReply = nullptr;
    QString m_gpuName;
    qint64 m_vramBytes = 0;
    QVariantList m_installed;
    QHash<QString, std::shared_ptr<Job>> m_jobs;
    QElapsedTimer m_lastProgress;
    int m_progressMs = 200;
    bool m_progressPending = false;
};

}
