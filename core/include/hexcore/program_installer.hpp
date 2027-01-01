#pragma once

#include "hexcore/async_tool.hpp"
#include "hexcore/confirmed_tool.hpp"
#include "hexcore/package_catalog.hpp"

namespace hexcore {

// Buscar programas para instalar, para el modo agente: `search_programs` (en
// el catálogo del sistema: winget en Windows, Flathub en Linux) y
// `program_details` (su ficha: editorial, web, licencia, de dónde baja). Solo
// lee: va puesta de entrada. Es el tema "Buscar programas"; instalar cuelga de
// él (`ProgramInstaller`).
class ProgramFinder : public AsyncTool {
    Q_OBJECT
public:
    explicit ProgramFinder(QObject* parent = nullptr);
    ~ProgramFinder() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool repeatable(const ToolCall&) const override { return true; }

    void run(const ToolCall& call, const ToolContext& context) override;
};

// Instalar un programa del catálogo, para el modo agente: `install_program`.
// Antes mira su ficha, y la tarjeta enseña el programa, su editorial, su web,
// su licencia, desde dónde baja y el comando exacto, con ▶. Pregunta siempre
// (también con «Aceptar lo seguro»). Lo que escribe el instalador queda en el
// chat como un comando más. En Windows, si el instalador pide ser
// administrador, lo pide el propio Windows; en Linux se instala para la
// persona (`flatpak --user`), sin contraseña.
class ProgramInstaller : public ConfirmedTool {
    Q_OBJECT
public:
    explicit ProgramInstaller(QObject* parent = nullptr);
    ~ProgramInstaller() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool repeatable(const ToolCall&) const override { return true; }

    // El comando con que se instala ese id, ya partido (programa y argumentos).
    static QStringList installCommand(const QString& manager, const QString& id);
    // Un id que se puede pasar tal cual (sin espacios ni nada raro).
    static bool validId(const QString& id);

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;
    void performed(const ToolCall& call, ToolResult* result) override;
    QString declined() const override;
    QString activityKind() const override { return QStringLiteral("programs"); }

private:
    QString m_manager;
    PackageInfo m_info;
    QStringList m_command;
    QString m_output;
    int m_exitCode = -1;
    QString m_ended;
};

}
