#pragma once

// `remember`, `correct` y `forget`: el modelo lleva la ficha de la persona (quién es, sus
// hábitos, lo que le gusta y lo que no). Decide él si algo compensa, en qué
// apartado va y si es importante; lo que se guarda y lo que se borra lo
// comprueba la memoria (`MemoryHooks::takeNote`, `fixNote` y `dropNote`). Interna de
// ChatSession.

#include "hexcore/chat_tool.hpp"

namespace hexcore::detail {

class MemoryTool : public ChatTool {
    Q_OBJECT
public:
    using ChatTool::ChatTool;

    // Las notas que se le atienden en un mensaje: el tope le hace elegir.
    static constexpr int kMaxNotes = 2;

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    void beginMessage() override { m_kept = 0; }
    void run(const ToolCall& call, const ToolContext& context) override;

private:
    int m_kept = 0;
};

}
