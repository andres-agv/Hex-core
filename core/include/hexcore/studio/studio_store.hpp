#pragma once

#include "hexcore/studio/studio_types.hpp"

#include <QTemporaryDir>

#include <memory>
#include <optional>

namespace hexcore::studio {

// Lo del Estudio en disco: `studio.db` con las peticiones y sus resultados, y la
// carpeta `studio/` con los ficheros hechos (y en `inputs/` las imágenes de
// partida, por su contenido). Aparte de las conversaciones a propósito: aquí no
// hay mensajes, y borrar lo uno no toca lo otro.
class StudioStore {
public:
    StudioStore();
    ~StudioStore();
    StudioStore(const StudioStore&) = delete;
    StudioStore& operator=(const StudioStore&) = delete;

    // Abre o crea lo del Estudio en esa carpeta de datos. Vacía: en memoria y en
    // una carpeta temporal (sin carpeta de datos, y en pruebas). Lo que se estaba
    // generando cuando Hex se cerró vuelve a la cola.
    bool open(const QString& dataFolder, QString* error = nullptr);
    bool isOpen() const;
    QString folder() const { return m_folder; }
    // La ruta de un fichero suyo, por su nombre; vacía si el nombre no es de aquí.
    QString path(const QString& name) const;

    // Guarda la petición con `variants` resultados en la cola. 0 si no se pudo.
    qint64 add(const QString& kind, const QString& model, const Form& form, int variants, QString* error = nullptr);
    // Otra variante de una petición guardada, con otra semilla.
    qint64 addVariant(qint64 request);
    // Todas, de la más nueva a la más antigua.
    QList<Request> requests() const;
    std::optional<Request> request(qint64 id) const;
    std::optional<Result> result(qint64 id) const;
    // El que toca: el más antiguo de la cola.
    std::optional<Result> next() const;
    int pending() const;
    bool update(const Result& result);
    // Quita un resultado y su fichero; con el último se va la petición, y con
    // ella las imágenes de partida que ya no use ninguna.
    bool removeResult(qint64 id);
    bool removeRequest(qint64 id);

    // Copia una imagen de partida a la carpeta. Devuelve su nombre; vacío si no
    // es una imagen que se pueda leer.
    QString importPicture(const QString& path, QString* error = nullptr);
    // Un nombre libre para el fichero de un resultado, con esa extensión.
    QString nameFor(const Result& result, const QString& suffix) const;

    // Lo que anunció cada modelo la última vez que se cargó (`ready.model`), por
    // el nombre de su fichero: con ello se pinta el formulario sin cargarlo.
    QJsonObject announcement(const QString& model) const;
    void keepAnnouncement(const QString& model, const QJsonObject& announced);

private:
    void dropInputs(const QStringList& names);

    QString m_connection;
    QString m_folder;
    std::unique_ptr<QTemporaryDir> m_temporary;
};

}
