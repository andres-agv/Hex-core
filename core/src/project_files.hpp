#pragma once

// Los ficheros de un proyecto que está en el ordenador: cuáles son para trabajar en
// ellos (ni dependencias, ni lo que sale de compilar, ni imágenes) y un mapa de sus
// carpetas para el modelo cuando son demasiados para nombrarlos. Interno.

#include <QHash>
#include <QString>
#include <QStringList>

#include <atomic>

namespace hexcore::detail {

struct ProjectFiles {
    QString root;
    QStringList files;      // desde `root`, lo de fuera antes que lo de dentro
    int others = 0;         // imágenes, programas…
    bool tooMany = false;   // no es un proyecto: es medio disco
};
ProjectFiles projectFiles(const QString& root, const std::atomic_bool* stop = nullptr);

// Lo que sale de compilar o es de un entorno: se reconoce por lo que deja dentro cada
// programa (`CMakeCache.txt`, `CACHEDIR.TAG`, `pyvenv.cfg`), no por su nombre.
bool builtFolder(const QString& path);

// Si un fichero está en una carpeta en la que no se mira, desde `root`. Recuerda las
// carpetas vistas: es para recorridos largos.
class SkippedFolders {
public:
    explicit SkippedFolders(const QString& root) : m_root(root) {}
    bool has(const QString& file);

private:
    bool skipped(const QString& folder);
    QString m_root;
    QHash<QString, bool> m_seen;
};

// «core/src/ (172), app/ (147)…»: hasta donde quepa, con las carpetas de más adentro
// juntas en la suya.
QString projectMap(const QStringList& files, int maxChars);

}
