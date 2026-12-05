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

class QNetworkReply;

namespace hexcore {

// Un modelo del catálogo: qué es y de dónde se baja. Un modelo es un solo
// fichero `.hnf`.
struct CatalogModel {
    QString id;
    QString name;
    QString family;
    QString aboutEn;
    QString aboutEs;
    QString parameters;     // «4B», «12B»…: tal cual lo pone el catálogo
    QString quantization;
    bool vision = false;
    bool tools = false;
    bool thinking = false;
    double memoryGb = 0;    // lo que pide para cargar, si lo dice
    QString minEngine;      // versión mínima del motor, si la pide
    QString file;           // nombre del .hnf, sin carpetas
    qint64 size = 0;
    QByteArray sha256;      // en hexadecimal, minúsculas
    QUrl url;
};

// Lee un catálogo (JSON, formato «hex-catalog» versión 1). Las entradas mal
// hechas se saltan y se cuentan en `skipped`. Las direcciones relativas se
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
    // Cada modelo del catálogo, con su estado aquí: ver `entries`.
    Q_PROPERTY(QVariantList catalog READ catalog NOTIFY catalogChanged)
    // Los .hnf de la carpeta: {file, path, size, catalogName}.
    Q_PROPERTY(QVariantList installed READ installed NOTIFY installedChanged)
public:
    explicit ModelLibrary(QObject* parent = nullptr);
    ~ModelLibrary() override;

    QString folder() const { return m_folder; }
    // Cambia la carpeta de modelos. Las descargas en marcha se paran.
    void setFolder(const QString& folder);
    QString catalogUrl() const { return m_catalogUrl.toString(); }
    void setCatalogUrl(const QUrl& url);

    QString catalogState() const { return m_catalogState; }
    QString catalogError() const { return m_catalogError; }
    // Cada entrada: los datos del modelo y `state` («available», «downloading»,
    // «verifying», «paused», «installed», «failed»), `received`, `error`.
    QVariantList catalog() const;
    QVariantList installed() const { return m_installed; }

    // Vuelve a pedir el catálogo.
    Q_INVOKABLE void refreshCatalog();
    // Vuelve a mirar qué .hnf hay en la carpeta.
    Q_INVOKABLE void refreshInstalled();
    // Baja (o sigue bajando) ese modelo del catálogo.
    Q_INVOKABLE void download(const QString& id);
    // Para la descarga y guarda lo bajado para seguir luego.
    Q_INVOKABLE void pause(const QString& id);
    // Para la descarga y tira lo bajado.
    Q_INVOKABLE void discard(const QString& id);
    // Borra un modelo de la carpeta. Devuelve vacío si se borró y, si no, por qué.
    Q_INVOKABLE QString remove(const QString& file);
    // La ruta completa de un fichero de la carpeta.
    Q_INVOKABLE QString pathOf(const QString& file) const;

    // Solo para las pruebas: cada cuánto, como poco, se avisa del progreso.
    void setProgressInterval(int ms) { m_progressMs = ms; }

signals:
    void folderChanged();
    void catalogChanged();
    void installedChanged();
    // Un modelo acabó de bajarse y ya está en la carpeta.
    void downloaded(const QString& id, const QString& path);

private:
    struct Job {
        QString id;
        QString state;       // como en `catalog`
        qint64 received = 0;
        qint64 total = 0;
        QString error;
        QNetworkReply* reply = nullptr;
        std::unique_ptr<QFile> file;
        std::unique_ptr<QCryptographicHash> hash;
        bool sawBody = false;
    };

    const CatalogModel* find(const QString& id) const;
    QString partPath(const CatalogModel& model) const;
    void start(Job& job, const CatalogModel& model);
    void hashExisting(const QString& id, qint64 offset);
    void request(Job& job, const CatalogModel& model);
    void finish(const QString& id);
    void fail(Job& job, const QString& error, bool keepPart);
    void stop(Job& job);
    void changed(bool force = false);

    QNetworkAccessManager m_network;
    QString m_folder;
    QUrl m_catalogUrl;
    QString m_catalogState = QStringLiteral("idle");
    QString m_catalogError;
    QList<CatalogModel> m_models;
    QNetworkReply* m_catalogReply = nullptr;
    QVariantList m_installed;
    QHash<QString, std::shared_ptr<Job>> m_jobs;
    QElapsedTimer m_lastProgress;
    int m_progressMs = 200;
    bool m_progressPending = false;
};

}
