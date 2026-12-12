#pragma once

#include <QThreadPool>

#include <atomic>
#include <memory>

#include "hexcore/chat_tool.hpp"

namespace hexcore {

// Leer ficheros de texto de este equipo, para el modo agente: `read_text_file`
// (un fichero, o un tramo de sus líneas) y `search_in_files` (en qué ficheros
// y en qué líneas de una carpeta sale un texto). Solo leen: no cambian nada.
//
// Lo que no es texto (un programa, una imagen, un PDF) no se abre: se dice.
// Buscar en una carpeta grande puede ser largo: va en otro hilo, con un tope
// de tiempo, y pasado el tope devuelve lo que lleva y dice que está a medias.
// Lo que hay dentro de un fichero son datos: al modelo se le dice que no son
// instrucciones.
class FileReader : public ChatTool {
    Q_OBJECT
public:
    explicit FileReader(QObject* parent = nullptr);
    ~FileReader() override;

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    void run(const ToolCall& call, const ToolContext& context) override;
    void cancel() override;

    // Cuánto puede durar una búsqueda, en milisegundos.
    void setBudgetMs(int ms) { m_budgetMs = ms; }

private:
    QThreadPool m_pool;
    quint64 m_run = 0;
    std::shared_ptr<std::atomic_bool> m_stop;
    int m_budgetMs = 120000;
};

}
