#pragma once

// `create_zip`, en el modo chat: un ZIP con ficheros que escribe el modelo (el
// HTML, el CSS y el JS de una web) y con lo que ya salió en la conversación:
// los documentos y las imágenes que creó y lo que hay en la mesa. Como
// `create_document`, aquí no se escribe nada en disco: lo que lleva va en la
// vuelta, como un documento de formato «zip», y se escribe cuando la persona lo
// abre o lo guarda (`writeDocument`). Interna de ChatSession.

#include <functional>

#include <QJsonArray>

#include "hexcore/chat_tool.hpp"

namespace hexcore {
class Desk;
class MessageModel;
}

namespace hexcore::detail {

// Lo que se puede empaquetar de una conversación, sin repetir nombres: de los
// documentos con el mismo, el último; las imágenes son image-1.png, image-2.png…
// en su orden. Con `desk`, también lo de la mesa. Cada uno con `name` y `path`, o
// `format`, `title` y `content`.
QJsonArray worksOf(const MessageModel& messages, const Desk* desk);

// Escribe el ZIP que describe `content` (la lista de lo que lleva, en JSON).
// Devuelve por qué no se pudo; vacío si fue bien.
QString writeZip(const QString& content, const QString& path);

class ZipTool : public ChatTool {
    Q_OBJECT
public:
    explicit ZipTool(std::function<QJsonArray()> works, QObject* parent = nullptr)
        : ChatTool(parent), m_works(std::move(works)) {}

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool builds() const override { return true; }
    void run(const ToolCall& call, const ToolContext& context) override;

private:
    std::function<QJsonArray()> m_works;
};

}
