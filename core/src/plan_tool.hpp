#pragma once

// `update_plan`: el plan de una tarea de muchos pasos: en el modo agente (bajar
// un proyecto, ver si se puede compilar, instalar lo que falte, compilar,
// corregir, pasar las pruebas, probarlo) o con la mesa de trabajo del chat
// (repasar todos los capítulos, escribir uno nuevo a partir de las notas). El modelo apunta los pasos y cómo
// comprobará cada uno; un paso solo se da por hecho diciendo qué se comprobó.
// La persona lo ve como una lista que se va tachando, y ChatSession, si el
// modelo acaba con pasos sin hacer, le devuelve el turno para que siga.
// Interna de ChatSession; vale para toda la conversación.

#include "hexcore/chat_tool.hpp"

#include <QJsonObject>
#include <QVariantMap>

namespace hexcore::detail {

class PlanTool : public ChatTool {
    Q_OBJECT
public:
    using ChatTool::ChatTool;

    struct Step {
        QString text;
        QString check;    // cómo se comprobará que salió bien
        QString status;   // pending, in_progress, done o blocked
        QString result;   // qué se comprobó (done) o por qué no se puede (blocked)
    };

    // Para qué trabajo es: cambia solo lo que se le explica al modelo.
    enum class Use { Commands, Documents };
    void setUse(Use use) { m_use = use; }

    void clear() { m_steps.clear(); }
    // Las vueltas de cada mensaje de una conversación que se reabre, en orden:
    // vale el último plan.
    void resume(const QJsonArray& rounds);
    const QList<Step>& steps() const { return m_steps; }
    // Hay plan y le quedan pasos por hacer, sin ninguno parado por la persona.
    bool unfinished() const;
    // Los pasos que quedan, en una línea cada uno, para recordárselos al modelo.
    QString remaining() const;
    // Solo falta el último paso, que suele ser contestar a la persona.
    bool onlyLastLeft() const;
    // Lo da por hecho con ese resultado y devuelve la tarjeta nueva.
    QVariantMap finishLast(const QString& result);
    QJsonObject card() const;

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool repeatable(const ToolCall&) const override { return true; }
    void run(const ToolCall& call, const ToolContext& context) override;

    // Lo que dice la llamada, o el porqué para el modelo si no vale.
    static QList<Step> parse(const QJsonObject& arguments, QString* why);

private:
    QList<Step> m_steps;
    Use m_use = Use::Commands;
};

}
