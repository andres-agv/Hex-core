#pragma once

// Las herramientas del chat que no son de la web: crear documentos y crear
// imágenes. Internas de ChatSession; no son API pública.

#include <functional>

#include "hexcore/chat_tool.hpp"

namespace hexcore::detail {

// `create_document`: el modelo escribe el documento en Markdown y elige el
// formato. Nada se escribe en disco aquí: el documento va en la vuelta y se
// escribe cuando la persona lo ve o lo guarda. Tres intentos fallidos por
// mensaje y se le dice que pare; si la persona pidió recordar algo (lo guarda
// la memoria) y no un documento, no se crea.
class DocumentTool : public ChatTool {
    Q_OBJECT
public:
    using ChatTool::ChatTool;

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    ToolActivity preparing(const ToolCall& partial) const override;
    QString unavailable() const override;

    bool builds() const override { return true; }
    // El mismo Excel que se le pidió corregir: no sabe.
    bool repeatable(const ToolCall& call) const override;
    void beginMessage() override {
        m_failures = m_wrong = 0;
        m_uncorrected.clear();
    }
    void run(const ToolCall& call, const ToolContext& context) override;

private:
    int m_failures = 0;
    // Un Excel con fórmulas mal: cuántos lleva y lo que llevaba el último.
    int m_wrong = 0;
    QString m_uncorrected;
};

// `create_image`: la imagen la hace el modelo de imagen, en otro motor y con
// su propia máquina de estados, que es de ChatSession (`start`). Aquí solo se
// declara, se explica y se pasa la llamada; el resultado lo entrega quien la
// empezó, cuando la imagen está hecha.
class ImageTool : public ChatTool {
    Q_OBJECT
public:
    // `start` empieza la imagen y devuelve, si no se puede, el porqué para el
    // modelo; vacío si ya está en marcha.
    explicit ImageTool(std::function<QString(const ToolCall&)> start, QObject* parent = nullptr)
        : ChatTool(parent), m_start(std::move(start)) {}

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    void run(const ToolCall& call, const ToolContext& context) override;

private:
    std::function<QString(const ToolCall&)> m_start;
};

// Las del modo agente que trae Hex (mirar el disco, la papelera, mover,
// cerrar programas, leer ficheros), en el orden del catálogo. Hijas de `parent`.
QList<ChatTool*> agentTools(QObject* parent);

}
