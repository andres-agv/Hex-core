#pragma once

// Recorrer carpetas del disco, para las herramientas del modo agente: el
// recorrido con su tope y lo que comparten al decir rutas y tamaños. Interno.

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QString>
#include <QStringList>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

#include "hexcore/own_folders.hpp"

namespace hexcore::detail {

inline QString native(const QString& path) {
    return QDir::toNativeSeparators(path);
}

// Lo que se añade a una ruta que es de Hex (o tiene algo de Hex dentro), para
// que el modelo no proponga quitarla: las herramientas tampoco lo harían.
inline QString hexMark(const QString& path) {
    if (insideHex(path))
        return QStringLiteral(" [Hex's own: never suggest removing it]");
    if (touchesHex(path))
        return QStringLiteral(" [has Hex's own folders inside: never suggest removing it whole]");
    return {};
}

// «1.4 GB», siempre con punto: lo lee el modelo, no la persona.
inline QString sizeText(qint64 bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = double(bytes);
    int unit = 0;
    while (value >= 1024 && unit < 4) {
        value /= 1024;
        ++unit;
    }
    return unit == 0 ? QStringLiteral("%1 B").arg(bytes)
                     : QStringLiteral("%1 %2").arg(QString::number(value, 'f', 1), QLatin1String(units[unit]));
}

namespace fs = std::filesystem;

inline fs::path toFs(const QString& path) {
    return fs::path(path.toStdU16String());
}

inline QString fromFs(const fs::path& path) {
    return QString::fromStdU16String(path.generic_u16string());
}

// La hora de un fichero como QDateTime; inválida si no se pudo leer (llega como
// `min()`). Sin `std::chrono::clock_cast`, que el GCC 11 de Ubuntu 22.04 (donde
// se monta el AppImage) no tiene: se pasa por la diferencia con «ahora» de los
// dos relojes, que se equivoca en microsegundos.
inline QDateTime fileTime(fs::file_time_type time) {
    if (time == fs::file_time_type::min())
        return {};
    const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        time - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return QDateTime::fromMSecsSinceEpoch(
        std::chrono::duration_cast<std::chrono::milliseconds>(system.time_since_epoch()).count());
}

// Un recorrido con su tope: se para si se cancela o se pasa de tiempo. De vez
// en cuando dice por `tick` cuántos ficheros lleva vistos.
struct Budget {
    std::shared_ptr<std::atomic_bool> stop;
    QElapsedTimer clock;
    int ms = 0;
    std::function<void(qint64)> tick;
    qint64 seen = 0;
    qint64 lastTick = 0;
    bool spent() const { return stop->load() || clock.elapsed() > ms; }
};

// Cada cuánto se dice por dónde va.
inline constexpr int kTickMs = 1500;

// Pasa por todos los ficheros de `root`, carpetas dentro de carpetas, sin
// seguir enlaces ni uniones (ni son carpeta ni fichero corriente para
// `symlink_status`). `visit` recibe la carpeta y el fichero. false si se quedó
// a medias. Con std::filesystem y no con QDirIterator: el tamaño y la fecha
// vienen ya con el listado de la carpeta, sin otra consulta por fichero.
template <typename Visit>
bool walk(const fs::path& root, Budget& budget, Visit&& visit) {
    std::vector<fs::path> pending{root};
    while (!pending.empty()) {
        if (budget.spent())
            return false;
        if (budget.tick && budget.clock.elapsed() - budget.lastTick > kTickMs) {
            budget.lastTick = budget.clock.elapsed();
            budget.tick(budget.seen);
        }
        const fs::path folder = std::move(pending.back());
        pending.pop_back();
        std::error_code error;
        fs::directory_iterator entries(folder, fs::directory_options::skip_permission_denied, error);
        for (; !error && entries != fs::directory_iterator(); entries.increment(error)) {
            std::error_code ignored;
            const fs::file_status status = entries->symlink_status(ignored);
            if (fs::is_directory(status)) {
                pending.push_back(entries->path());
            } else if (fs::is_regular_file(status)) {
                ++budget.seen;
                visit(folder, *entries);
            }
        }
    }
    return true;
}

inline qint64 sizeOf(const fs::directory_entry& file) {
    std::error_code ignored;
    const auto size = file.file_size(ignored);
    return ignored ? 0 : qint64(size);
}

// Borra `path` con todo lo que tenga dentro y sigue aunque algo no se deje:
// cuenta en `left` lo que queda y apunta lo primero. De un enlace o una unión
// a otra carpeta se quita el enlace, nunca lo que hay detrás.
// `failed`, si se da, se queda con los primeros que no se pudieron borrar.
inline void removeTree(const fs::path& path, int* left, QString* first, QStringList* failed = nullptr) {
    std::error_code error;
    const fs::file_status status = fs::symlink_status(path, error);
    if (!error && fs::is_directory(status)) {
        std::vector<fs::path> inside;
        for (fs::directory_iterator it(path, error), end; !error && it != end; it.increment(error))
            inside.push_back(it->path());
        for (const fs::path& child : inside)
            removeTree(child, left, first, failed);
        error.clear();
    }
    if (!error)
        fs::remove(path, error);
    if (error) {
        if (*left == 0)
            *first = fromFs(path);
        if (failed && failed->size() < 2000)
            failed->append(fromFs(path));
        ++*left;
    }
}

}
