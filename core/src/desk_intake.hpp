#pragma once

// Pasar a la mesa lo que ya está en la conversación, sin que la persona lo
// guarde y lo vuelva a cargar: lo que creó el modelo, con el botón de su ficha
// (`ChatSession::toDesk`) o pidiéndoselo (`to_desk`), y un ZIP que mandó ella,
// que se descomprime antes. Los ficheros se escriben de verdad: junto a los de
// la mesa o, con ella vacía, en una carpeta propia en Documentos/Hex; un ZIP,
// siempre en la suya. Interna de ChatSession.

#include <functional>

#include <QJsonArray>
#include <QStringList>

#include "hexcore/async_tool.hpp"
#include "zip_reader.hpp"

namespace hexcore {
class Desk;
}

namespace hexcore::detail {

struct DeskIntake {
    QStringList names;   // cómo se llaman en la mesa
    QStringList paths;   // y dónde están
    QString folder;
    int others = 0;      // de un ZIP: los que solo quedan en la carpeta
    QString error;       // en inglés; vacío si fueron todos
};

// Pone en la mesa los documentos de `works` (`name`, `format` y `content`, como
// los da `worksOf`). Un PDF o un Word van con su Markdown, que es lo que la mesa
// sabe cambiar. Uno que ya está con ese nombre se pone al día y su versión
// anterior se guarda, salvo que `mayReplace` diga que no: entonces es otro fichero.
// `project`: cómo se llama la carpeta, si hay que hacerla.
DeskIntake putOnDesk(Desk* desk, const QJsonArray& works, const QString& project,
                     const std::function<bool(const QString&)>& mayReplace = {});

// Pone en la mesa lo que se puede leer de un ZIP ya descomprimido: el código y
// los textos. No las dependencias (`node_modules`, `.git`…), ni lo enorme, ni
// más de `kMaxFromZip`: eso queda en la carpeta.
DeskIntake putOnDesk(Desk* desk, const Unpacked& unpacked);
constexpr int kMaxFromZip = 200;

// Si un fichero de un proyecto (`inside`, desde su carpeta) es para trabajar en él, y las
// carpetas en las que no se mira: dependencias y lo de otros programas.
bool forDesk(const QString& inside, qint64 size);
bool vendoredFolder(const QString& name);

class ToDeskTool : public AsyncTool {
    Q_OBJECT
public:
    // `works`: lo que hay en la conversación; un ZIP adjunto, con `zip` (su ruta).
    // `project`: el nombre para la carpeta de lo creado.
    ToDeskTool(Desk* desk, std::function<QJsonArray()> works, std::function<QString()> project,
               QObject* parent = nullptr)
        : AsyncTool(parent), m_desk(desk), m_works(std::move(works)), m_project(std::move(project)) {}
    ~ToDeskTool() override { stopWork(); }

    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool builds() const override { return true; }
    void run(const ToolCall& call, const ToolContext& context) override;
    void cancel() override;
    // Parar espera a que se deshaga lo descomprimido.
    bool performing() const override { return m_unpacking; }
    void wrapUp() override;

private:
    void finish(const ToolCall& call, const QList<DeskIntake>& done);

    Desk* m_desk;
    std::function<QJsonArray()> m_works;
    std::function<QString()> m_project;
    bool m_unpacking = false;
};

}
