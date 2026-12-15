#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "hexcore/chat_tool.hpp"

namespace hexcore {

struct AgentProfile;

// Las herramientas del modo agente: el catálogo (las que trae Hex y las que
// se enchufen), las que la persona tiene encendidas y la pregunta que una de
// ellas le está haciendo.
//
// Lo que la persona elige es una entrada del catálogo, no una herramienta:
// varias con el mismo `info().id` son una sola entrada (la papelera: mandar
// a ella y vaciarla), que se enseña con el título de la primera y las
// enciende o apaga juntas. No sabe nada del turno: `ChatSession` le pregunta
// cuáles valen en un mensaje y le pasa lo que una herramienta pide.
class AgentToolset : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    const QList<ChatTool*>& tools() const { return m_tools; }
    // De cada una, `id`, `title`, `summary`, `changes`, `within` e `icon`.
    QVariantList catalog() const;
    // La primera de esa entrada; nullptr si no hay.
    ChatTool* find(const QString& id) const;
    // Detrás de las que hay. False sin `info().id`, o si ese id ya está y no
    // es `shared` (otra herramienta de una entrada que ya existe: solo las de
    // Hex; una de fuera no se cuela en una entrada ajena).
    bool add(ChatTool* tool, bool shared = false);
    // False si no estaba. Deja de estar elegida y, si preguntaba, ya no pregunta.
    bool remove(ChatTool* tool);

    // Las encendidas (sus ids), en el orden del catálogo.
    QStringList chosen() const { return m_chosen; }
    // Solo las que existen y, de las que cuelgan de otra, solo con esa puesta.
    // Un id de antes (`renamed`) vale por el de ahora.
    void setChosen(const QStringList& ids);
    // El id de ahora de una entrada que se llamó de otra manera.
    static QString renamed(const QString& id);
    // Lo de entrada, mientras la persona no elija: las que solo leen.
    void chooseReadOnly();
    // Las encendidas que el perfil del modelo admite: las de un mensaje.
    QList<ChatTool*> allowed(const AgentProfile& profile) const;

    // Lo que espera permiso (ver `ChatSession::permission`); vacío si nada.
    QVariantMap permission() const { return m_permission; }
    bool asking() const { return m_asker != nullptr; }
    void ask(ChatTool* tool, const ToolPermission& asked);
    // Lo que la persona contestó: deja de esperarse y devuelve la herramienta
    // que preguntaba (nullptr si ninguna), a la que quien llama le dice el sí
    // o el no (`permit`). En `record`, lo que queda apuntado con la llamada:
    // el botón que pulsó y sobre qué.
    ChatTool* answer(bool allowed, QJsonObject* record);
    // Ya no se espera permiso de nadie (el turno se paró). No se le dice nada
    // a la herramienta: de pararla se encarga quien para el turno.
    void clearPermission();

signals:
    void catalogChanged();
    void chosenChanged();
    void permissionChanged();

private:
    QList<ChatTool*> m_tools;
    QStringList m_chosen;
    QVariantMap m_permission;
    ChatTool* m_asker = nullptr;
    // Cada pregunta lleva su número (`serial`): quien contesta desde fuera
    // dice a cuál, y un sí tardío no aprueba la siguiente.
    qint64 m_serial = 0;
};

}
