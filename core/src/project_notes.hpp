#pragma once

// El plan y las notas del agente, en un fichero del proyecto (`HEX.md`): el plan lo
// escribe Hex con cada `update_plan` y las notas las apunta el modelo (`save_note`). Es
// un Markdown corriente, en la mesa, que la persona puede leer y cambiar. Con él, lo
// que hace falta para seguir no se pierde al compactar ni al empezar otra conversación
// sobre el mismo proyecto. Aquí, dónde va y cómo se escribe; cuándo, en agent_desk.

#include <QList>
#include <QString>
#include <QStringList>

#include "plan_tool.hpp"

namespace hexcore {
class Desk;
}

namespace hexcore::detail {

inline constexpr QLatin1String kNotesFile("HEX.md");

// La carpeta del proyecto en el que está ese fichero: la que ya tiene un HEX.md o un
// `.git`, subiendo desde la suya, y si no, la suya. Vacía si es una carpeta de la
// persona o de todos (el Escritorio, Documentos…): ahí no se deja nada.
QString projectFolderOf(const QString& file);

// El plan como lista de Markdown, con lo que se comprobó en cada paso.
QString planText(const QList<PlanTool::Step>& steps, bool spanish);
// `text` con ese plan en su apartado y lo demás como estaba.
QString withPlan(const QString& text, const QString& plan);
// `text` con esa nota al final del apartado de notas.
QString withNote(const QString& text, const QString& note, bool spanish);
// Lo que cabe en `maxChars`: el plan y, de las notas, las últimas.
QString shortenedNotes(const QString& text, int maxChars);

class ProjectNotes {
public:
    explicit ProjectNotes(Desk* desk) : m_desk(desk) {}

    // La carpeta del proyecto que hay en la mesa; vacía si no hay o no es un proyecto.
    QString folder() const;
    // El fichero: el de la mesa o el que ya había en el proyecto. Vacío si no hay.
    QString path() const;
    // Si el proyecto ya tenía uno, a la mesa.
    void open();
    QString text() const;

    // Escriben el fichero, y lo crean si hace falta: en el proyecto o, sin él, en una
    // carpeta de Documentos/Hex con el nombre `project`. La versión anterior se guarda
    // una vez por mensaje (`newMessage`): el plan cambia a cada paso.
    bool savePlan(const QList<PlanTool::Step>& steps, const QString& project, bool spanish, QString* why);
    bool addNote(const QString& note, const QString& project, bool spanish, QString* why);
    void newMessage() { m_kept = false; }

private:
    bool read(QString* text, QString* why) const;
    bool put(const QString& text, const QString& project, QString* why);

    Desk* m_desk;
    bool m_kept = false;
};

}
