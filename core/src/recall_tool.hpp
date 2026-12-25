#pragma once

// `recall`: el modelo busca en las conversaciones anteriores con la persona.
// Aparte de `MemoryTool`, que lleva la ficha: esto no cambia nada y lo que
// devuelve son citas. Qué se encuentra lo decide la memoria
// (`MemoryHooks::recall`). Interna de ChatSession.

#include "hexcore/chat_tool.hpp"

#include <QSet>

namespace hexcore::detail {

class RecallTool : public ChatTool {
    Q_OBJECT
public:
    using ChatTool::ChatTool;

    // Cada búsqueda es otra pasada del modelo: segundos de espera.
    static constexpr int kMaxSearches = 2;

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    void beginMessage() override {
        m_searches = 0;
        m_looked.clear();
        m_repeated = false;
    }
    void run(const ToolCall& call, const ToolContext& context) override;

private:
    int m_searches = 0;
    QSet<QString> m_looked;  // las palabras y las fechas con que se ha buscado
    bool m_repeated = false; // ya se le dijo que eran las mismas palabras
};

}
