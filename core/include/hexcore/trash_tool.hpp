#pragma once


#include <functional>
#include <memory>

#include "hexcore/confirmed_tool.hpp"

namespace hexcore {

// Mandar ficheros y carpetas a la papelera, para el modo agente:
// `move_to_trash`. Cambia cosas en el equipo, así que nunca lo hace sola: mide
// lo que se le pide, se lo enseña a la persona (`permissionNeeded`) y espera su
// respuesta (`permit`). Va a la papelera del sistema, no es un borrado
// definitivo. Se niega, sin preguntar siquiera, con lo que no se debe tocar: la
// raíz de un disco, las carpetas del sistema, la de la persona entera y sus
// carpetas de siempre (lo de dentro sí), y con rutas que no existen o no son
// completas. Y con lo que no cabe en la papelera: Windows, cuando se llena,
// borra del todo lo más antiguo que hubiera para hacer sitio, y eso ya no se
// podría recuperar; así que solo se manda lo que cabe en el sitio que le queda.
class TrashTool : public ConfirmedTool {
    Q_OBJECT
public:
    // Manda una ruta a la papelera; false y el porqué si no pudo.
    using Mover = std::function<bool(const QString& path, QString* why)>;

    // La papelera del disco de una ruta: su tope y lo que ya tiene, en bytes.
    // `limit` < 0 si no tiene tope que se sepa; `off` si en ese disco lo que se
    // manda se borra del todo.
    struct Bin {
        qint64 limit = -1;
        qint64 used = 0;
        bool off = false;
    };
    using BinOf = std::function<Bin(const QString& path)>;

    // La misma herramienta hace de dos entradas del catálogo: `trash`
    // (`move_to_trash`, a la papelera) y `delete` (`delete_permanently`, borra
    // del todo, sin papelera ni vuelta atrás; para lo que no cabe en ella o
    // cuando la persona lo quiere así). Las dos con el mismo permiso y las
    // mismas negativas.
    enum class Mode { RecycleBin, ForGood };

    explicit TrashTool(QObject* parent = nullptr, Mode mode = Mode::RecycleBin);
    ~TrashTool() override;

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;


    // Con qué se manda a la papelera: lo de entrada, la del sistema. Las
    // pruebas ponen otro para no llenar la de verdad.
    void setMover(Mover mover) { m_mover = std::move(mover); }
    // Cómo se sabe el sitio de la papelera: lo de entrada, la del sistema.
    void setBin(BinOf bin) { m_bin = std::move(bin); }
    static Bin systemBin(const QString& path);
    // Por qué no se puede mandar esa ruta a la papelera; vacío si se puede.
    // Mira la ruta y adonde lleva de verdad (una unión o un enlace a una
    // carpeta protegida no la desprotege).
    static QString refusal(const QString& path);
    // Lo mismo para una ruta ya limpia, sin mirar adónde lleva.
    static QString protectedWhy(const QString& path);
    // La ruta está dentro de una carpeta del sistema operativo.
    static bool insideSystem(const QString& path);
    // Lo mismo para un sitio donde se va a dejar algo, exista ya o no: mira
    // también adonde lleva de verdad (por una unión o un enlace, «C:\\x\\sitio»
    // puede ser una carpeta del sistema con otro nombre).
    static bool landsInSystem(const QString& path);

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;
    QString declined() const override;

private:
    const Mode m_mode;
    bool forGood() const { return m_mode == Mode::ForGood; }
    Mover m_mover;
    BinOf m_bin;
    // Las rutas de la llamada que espera el permiso, ya comprobadas. Solo
    // las toca el hilo de trabajo.
    QStringList m_paths;
};

}
