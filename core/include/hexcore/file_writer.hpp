#pragma once

#include "hexcore/confirmed_tool.hpp"

namespace hexcore {

// Crear un documento en este equipo, para el modo agente: `create_file`. El
// modelo lo escribe en Markdown y la extensión de la ruta dice el formato
// (txt, md, docx o pdf), con el mismo generador que `create_document` del
// chat. Cuelga del tema "Ficheros" (`within` `files`) y pregunta antes. Nunca
// pisa nada: se escribe al lado y se le pone el nombre solo si sigue libre.
// Hecho, deja su ficha bajo la respuesta (como `show_file`), para abrirlo
// aquí o verlo y bajarlo desde el móvil.
class FileWriter : public ConfirmedTool {
    Q_OBJECT
public:
    explicit FileWriter(QObject* parent = nullptr);
    ~FileWriter() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    ToolActivity preparing(const ToolCall& partial) const override;
    QString unavailable() const override;
    // El mismo Excel que se le devolvió: no sabe corregirlo.
    bool repeatable(const ToolCall& call) const override;
    void beginMessage() override {
        m_refused = 0;
        m_refusedContent.clear();
    }

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;
    void performed(const ToolCall& call, ToolResult* result) override;

private:
    // Lo comprobado al preguntar: dónde, en qué formato y qué lleva.
    QString m_path;
    QString m_format;
    QString m_title;
    QString m_content;
    // Un Excel con fórmulas mal: cuáles, y cuántas veces se le ha devuelto.
    QString m_mistakes;
    int m_refused = 0;
    QString m_refusedContent;
};

}
