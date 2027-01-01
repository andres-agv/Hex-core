#pragma once

#include <functional>

#include "hexcore/confirmed_tool.hpp"
#include "hexcore/running_programs.hpp"

namespace hexcore {

// Cerrar los programas que no dejan borrar o mover algo, para el modo agente:
// `close_programs`. Se le da una ruta (cierra los que tienen algo de ahí
// abierto), los números de proceso que dio otra herramienta o el nombre del
// programa («cierra el RustDesk»: se busca por su ejecutable). Enseña a la
// persona qué programas son y no cierra nada sin su sí; lo que no estuviera
// guardado en ellos se pierde. Nunca cierra Hex ni su motor, lo del sistema
// operativo ni lo de otro usuario (`closeRefusal`). Cuelga del tema «Abrir programas».
class ProgramCloser : public ConfirmedTool {
    Q_OBJECT
public:
    using Finder = std::function<QList<RunningProgram>(const QStringList& paths)>;
    using Closer = std::function<bool(const RunningProgram& program, QString* why)>;
    using Lister = std::function<QList<RunningProgram>()>;

    explicit ProgramCloser(QObject* parent = nullptr);
    ~ProgramCloser() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    // Las pruebas ponen otros para no tocar programas de verdad.
    void setFinder(Finder finder) { m_finder = std::move(finder); }
    void setCloser(Closer closer) { m_closer = std::move(closer); }
    void setLister(Lister lister) { m_lister = std::move(lister); }

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;

private:
    Finder m_finder;
    Closer m_closer;
    Lister m_lister;
    // Los que se preguntaron: los que se cierran.
    QList<RunningProgram> m_asked;
    // Los que se dejaron sin preguntar, y por qué: también se le dicen al modelo.
    QStringList m_notes;
    // Se pidieron por su nombre, no por algo en uso.
    bool m_byName = false;
};

}
