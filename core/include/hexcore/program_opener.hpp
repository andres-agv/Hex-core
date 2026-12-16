#pragma once

#include <functional>

#include "hexcore/async_tool.hpp"
#include "hexcore/installed_apps.hpp"

namespace hexcore {

// Abrir los programas instalados, para el modo agente: `list_programs` (cuáles
// hay, o los que se llaman como algo) y `open_program` (abre uno por su
// nombre). Solo lo que sale en el menú del sistema (`installedApps`), nunca
// una ruta ni una orden, y sin argumentos: no puede abrir nada que la persona
// no pudiera abrir desde ese menú. Si el nombre vale para varios, no abre
// ninguno: se los dice al modelo para que elija o pregunte. Hex mismo no se
// abre (dos a la vez se pisan). No cambia nada en el equipo: va puesta de
// entrada y no pide permiso.
class ProgramOpener : public AsyncTool {
    Q_OBJECT
public:
    using Lister = std::function<QList<InstalledApp>()>;
    using Launcher = std::function<bool(const InstalledApp& app, QString* why)>;

    explicit ProgramOpener(QObject* parent = nullptr);
    ~ProgramOpener() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    void run(const ToolCall& call, const ToolContext& context) override;

    // Las pruebas ponen otros para no abrir programas de verdad.
    void setLister(Lister lister) { m_lister = std::move(lister); }
    void setLauncher(Launcher launcher) { m_launcher = std::move(launcher); }

private:
    Lister m_lister;
    Launcher m_launcher;
};

}
