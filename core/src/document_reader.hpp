#pragma once

// `read_document`: lo que no cabe de un documento adjunto. Al modelo se le da
// con el mensaje lo que entra en medio contexto; con esto sigue leyendo donde
// iba, salta a otro sitio o busca dentro. Interna de ChatSession.

#include "hexcore/chat_tool.hpp"

namespace hexcore::detail {

class DocumentReader : public ChatTool {
    Q_OBJECT
public:
    using ChatTool::ChatTool;

    // Los documentos de la conversación, con su texto entero. `given`: cuántos
    // caracteres del principio ya se le dieron. Uno con el mismo nombre que otro
    // ocupa su sitio.
    void clear() { m_documents.clear(); }
    void add(const QString& name, const QString& text, qsizetype given);
    // Las vueltas de una conversación que se reabre: se sigue donde se iba.
    void resume(const QJsonArray& rounds);
    bool any() const { return !m_documents.isEmpty(); }
    // Alguno no se le dio entero.
    bool hasMore() const;

    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool repeatable(const ToolCall& call) const override;
    void run(const ToolCall& call, const ToolContext& context) override;

private:
    struct Paper {
        QString name;
        QString text;
        qsizetype given = 0;
        // Por dónde se sigue si no se dice otra cosa.
        qsizetype next = 0;
    };
    // El que pide la llamada; nullptr, con el porqué para el modelo.
    Paper* find(const ToolCall& call, QString* why);
    void read(const ToolCall& call, Paper& paper, qsizetype room);
    void search(const ToolCall& call, const Paper& paper, const QString& wanted, qsizetype room);

    QList<Paper> m_documents;
};

}
