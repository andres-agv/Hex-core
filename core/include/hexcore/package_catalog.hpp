#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>

namespace hexcore {

// El catálogo de programas del sistema: `winget` en Windows y Flathub (con
// `flatpak`) en Linux. Lo que sale de él, ya leído, y cómo se le pregunta.

// Un resultado de buscar.
struct PackageHit {
    QString name;
    QString id;
    QString version;
    QString source;
};

// La ficha de un programa: de dónde viene, antes de instalarlo.
struct PackageInfo {
    QString name;
    QString id;
    QString version;
    QString publisher;
    QString homepage;
    QString license;
    // Desde dónde baja el instalador (winget), o el repositorio (flatpak).
    QString installerUrl;
    QString description;
};

// Lo que contesta un programa del catálogo.
struct CatalogRun {
    bool started = false;
    bool stopped = false;
    bool timedOut = false;
    int exitCode = -1;
    // Su salida, ya sin las líneas que solo dibujan el progreso.
    QString output;
    QString error;
};

// Cuál hay en este equipo: «winget», «flatpak» o vacío.
QString packageManager();

// Lo que escribe `winget search` (una tabla con columnas de ancho fijo).
QList<PackageHit> parseWingetSearch(const QString& output);
// Lo que escribe `winget show` («Clave: valor», con la descripción sangrada).
PackageInfo parseWingetShow(const QString& output);
// Lo que escribe `flatpak search --columns=name,application,version,remotes`.
QList<PackageHit> parseFlatpakSearch(const QString& output);
// Lo que escribe `flatpak remote-info <remoto> <id>`.
PackageInfo parseFlatpakInfo(const QString& output);

// Quita lo que solo dibuja el progreso: lo que una línea pinta encima con
// `\r`, las ruedas (- \ | /) y las barras (█ ▒).
QString withoutProgress(const QString& output);
// El porcentaje que dice ahora una barra de progreso, o -1.
int progressPercent(const QString& chunk);

// Lanza el programa sin consola y espera (con tope y parando si `stop`). Cada
// trozo que escribe, tal cual, va a `onOutput` si lo hay.
CatalogRun runCatalog(const QString& program, const QStringList& arguments, qint64 limitMs,
                      const std::shared_ptr<std::atomic_bool>& stop = {},
                      const std::function<void(const QString&)>& onOutput = {});

}
