#pragma once

#include "hexcore/async_tool.hpp"

namespace hexcore {

// Empaquetar ficheros y carpetas de este equipo en un ZIP, y descomprimir uno,
// para el modo agente: `pack_files` y `unpack_zip` (este, siempre en una carpeta
// nueva). Es propia del modo, como el plan: no sale en el catálogo y no
// pide permiso, porque nada de lo que hay cambia. Lo que se empaqueta solo se
// lee y el ZIP es siempre un fichero nuevo: si el nombre está cogido, lleva un
// número. Se escribe al lado y se le pone el nombre al acabar; parado a medias,
// no queda nada. No sigue enlaces. Hecho, deja su ficha bajo la respuesta.
class FilePacker : public AsyncTool {
    Q_OBJECT
public:
    explicit FilePacker(QObject* parent = nullptr) : AsyncTool(parent) {}
    ~FilePacker() override { stopWork(); }

    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    void run(const ToolCall& call, const ToolContext& context) override;
    void cancel() override;
    // Parar espera a que se deshaga lo escrito.
    bool performing() const override { return m_packing; }
    void wrapUp() override;

private:
    bool m_packing = false;
};

}
