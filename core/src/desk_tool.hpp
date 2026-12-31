#pragma once

// Las herramientas de la mesa de trabajo (desk.hpp), en el modo chat: `desk_read` lee un fichero por secciones, líneas o lo que
// contenga una palabra; `desk_edit` cambia un solo trozo, que tiene que estar
// en el fichero una sola vez; `desk_write` lo reescribe entero (cuando cambia
// casi todo, sin copiar el texto viejo); `desk_create` hace uno nuevo. Solo sobre los
// ficheros de la mesa, y todo lo que escribe lo escribe la mesa, que guarda
// antes la versión anterior. Interna de ChatSession.

#include <functional>

#include "hexcore/chat_tool.hpp"

namespace hexcore {
class Desk;
}

namespace hexcore::detail {

class DeskTool : public ChatTool {
    Q_OBJECT
public:
    // `project`: el nombre de la carpeta para lo que cree con la mesa vacía.
    DeskTool(Desk* desk, std::function<QString()> project, QObject* parent = nullptr)
        : ChatTool(parent), m_desk(desk), m_project(std::move(project)) {}

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    ToolActivity preparing(const ToolCall& partial) const override;
    ToolActivity reading(const QList<ToolCall>& calls) const override;
    QString unavailable() const override;
    // Leer otra vez lo mismo tras un cambio da otra cosa.
    bool repeatable(const ToolCall& call) const override;
    void run(const ToolCall& call, const ToolContext& context) override;

private:
    ToolResult read(const ToolCall& call, const QString& path, int room) const;
    ToolResult edit(const ToolCall& call, const QString& path);
    ToolResult write(const ToolCall& call, const QString& path);
    QJsonObject changeCard(const QString& path, int line, const QString& removed, const QString& added,
                           const QString& version) const;
    ToolResult create(const ToolCall& call);
    // Por qué no se escribe `after` en lugar de `before`: dejaría el mismo pasaje
    // dos veces. Vacío si no lo hace. En código no se mira.
    static QString repeats(const QString& name, const QString& before, const QString& after, const QString& how);

    Desk* m_desk;
    std::function<QString()> m_project;
    static const QString kRemake;
};

}
