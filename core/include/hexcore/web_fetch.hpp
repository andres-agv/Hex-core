#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

namespace hexcore {

// Pedir a la web desde el hilo de una herramienta, esperando la respuesta: lo
// que usan las herramientas de descargar programas. Solo a Internet: una
// dirección de este equipo o de la red de casa se rechaza, también si se llega
// por una redirección. No manda cookies ni credenciales.

struct WebAnswer {
    int status = 0;
    QUrl url;              // la final, tras las redirecciones
    QStringList hops;      // los sitios por los que pasó (hosts), en orden
    bool downgraded = false; // alguna redirección pasó de https a http
    QString contentType;
    QString fileName;      // el de Content-Disposition, si lo hay
    qint64 length = -1;    // Content-Length, si lo hay
    QByteArray body;
    QString error;
};

// Pide `url` y lee como mucho `maxBytes` del cuerpo (0: solo las cabeceras).
WebAnswer webGet(const QUrl& url, qint64 maxBytes, const QList<QPair<QByteArray, QByteArray>>& headers = {},
                 const std::shared_ptr<std::atomic_bool>& stop = {});

struct WebSaved {
    QUrl url;
    QString path;
    qint64 size = 0;
    QByteArray sha256;     // en hexadecimal
    bool stopped = false;
    QString error;
};

// Baja `url` a `path` (pasando por `path.part`, que se quita al acabar bien),
// con su huella SHA-256. `progress` recibe lo bajado y el total (-1 si no se
// sabe). Se corta si pasa de `maxBytes` o si no llega nada en un minuto.
WebSaved webSave(const QUrl& url, const QString& path, qint64 maxBytes,
                 const std::shared_ptr<std::atomic_bool>& stop,
                 const std::function<void(qint64, qint64)>& progress = {});

// ---- GitHub ----

// «dueño/nombre» de lo que se escriba: «dueño/nombre», «github.com/dueño/nombre»
// o cualquier dirección de dentro del repositorio. Vacío si no lo es.
QString gitHubRepo(const QString& text);

// Un archivo de una versión publicada:
// https://github.com/dueño/nombre/releases/download/etiqueta/archivo
struct GitHubAssetUrl {
    QString repo;
    QString tag;
    QString name;
    bool valid() const { return !repo.isEmpty(); }
};
GitHubAssetUrl gitHubAssetUrl(const QUrl& url);

struct GitHubAsset {
    QString name;
    QString url;           // browser_download_url
    qint64 size = 0;
    qint64 downloads = 0;
    QString sha256;        // de «digest» («sha256:…»), si GitHub lo da
};

struct GitHubRelease {
    QString tag;
    QString name;
    QString published;     // fecha ISO
    bool prerelease = false;
    QList<GitHubAsset> assets;
};

struct GitHubRepoInfo {
    QString fullName;
    QString description;
    qint64 stars = 0;
    QString license;
    QString homepage;
    bool archived = false;
    QString pushed;        // fecha ISO del último cambio
};

GitHubRelease parseGitHubRelease(const QJsonObject& json);
GitHubRepoInfo parseGitHubRepo(const QJsonObject& json);

// Lo que da la API de GitHub (sin cuenta: 60 consultas por hora). `path` va
// tras «https://api.github.com/». En `error`, por qué no.
QJsonObject gitHubApi(const QString& path, QString* error, const std::shared_ptr<std::atomic_bool>& stop = {});

}
