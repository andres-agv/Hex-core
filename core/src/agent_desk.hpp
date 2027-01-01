#pragma once

// La mesa de trabajo en el modo agente. Es la misma que la del chat (desk.hpp), con lo
// que cambia: se llena con ficheros que ya están en el ordenador (`desk_add`, que
// pregunta) y con lo que el agente crea; los comandos pueden cambiar sus ficheros, así
// que se mira tras cada herramienta; y el plan y las notas del proyecto se guardan en
// un fichero suyo (project_notes). Interna de ChatSession.

#include <functional>

#include <QJsonArray>
#include <QMutex>

#include "hexcore/confirmed_tool.hpp"
#include "project_files.hpp"
#include "project_notes.hpp"

namespace hexcore::detail {

// Lo que se pone en la mesa de una carpeta de una vez: más ya no es para leerlo.
constexpr int kMaxFromFolder = 100;
// De una parte de un proyecto abierto, menos: no hacen falta todos para usar uno.
constexpr int kMaxFromPart = 30;

// `desk_add`: pone en la mesa un fichero o una carpeta del ordenador. Pregunta, porque
// desde entonces los puede cambiar sin preguntar (queda siempre la versión de antes).
class DeskAdder : public ConfirmedTool {
    Q_OBJECT
public:
    explicit DeskAdder(QObject* parent = nullptr) : ConfirmedTool(parent) {}
    ~DeskAdder() override { stopWork(); }

    // Un proyecto con más ficheros de los que caben en la mesa se abre entero con un solo
    // permiso: se ponen los de fuera y los demás van entrando cuando se nombran (`reach`).
    QString reach(const QString& name) const;
    // Cuáles son y qué carpetas tienen, para el índice; vacío si no hay.
    QString projects() const;
    void forget();

    // No está en el catálogo: va con la mesa. Es para el permiso.
    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;
    void performed(const ToolCall& call, ToolResult* result) override;
    QString declined() const override;
    QString activityKind() const override { return QStringLiteral("document"); }

private:
    // Si `path` está dentro de un proyecto que la persona ya dejó abrir.
    bool granted(const QString& path) const;

    QStringList m_found;
    int m_others = 0;        // de una carpeta: los que no se ponen
    ProjectFiles m_big;      // la carpeta, si no cabe entera en la mesa
    bool m_inside = false;   // y es parte de uno ya abierto: solo se enseña lo que hay
    // Los proyectos abiertos en esta conversación. Lo miran este hilo y el del trabajo.
    mutable QMutex m_lock;
    QList<ProjectFiles> m_open;
};

// `save_note`: una nota en el fichero del proyecto.
class NoteTool : public ChatTool {
    Q_OBJECT
public:
    // Guarda la nota; devuelve por qué no se pudo, o vacío.
    using Save = std::function<QString(const QString&)>;
    explicit NoteTool(Save save, QObject* parent = nullptr) : ChatTool(parent), m_save(std::move(save)) {}

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    void run(const ToolCall& call, const ToolContext& context) override;

private:
    Save m_save;
};

class AgentDesk : public QObject {
public:
    struct About {
        std::function<QString()> project;   // cómo se llama la carpeta, si hay que hacerla
        std::function<bool()> spanish;      // en qué idioma se escribe el fichero
    };
    AgentDesk(Desk* desk, const PlanTool* plan, About about, QObject* parent);

    // `desk_add` y `save_note`: van con las de la mesa.
    QList<ChatTool*> tools() const { return {m_adder, m_noter}; }

    // Otra conversación.
    void clear();
    // Llega un mensaje: las notas que ya tenía el proyecto, a la mesa.
    void newMessage();
    // Acabó una herramienta. Pone en la mesa lo que haya dejado para ella (`desk` en
    // `extra`, unas rutas), mira qué cambió y apunta el plan.
    void toolDone(ToolResult* result);
    // El plan cambió sin una llamada: su último paso se dio por hecho.
    void planFinished() {
        m_planChanged = true;
        savePlan();
    }
    // La carpeta desde la que se nombran los ficheros en el índice.
    QString folder() const;
    QString reach(const QString& name) const { return m_adder->reach(name); }
    QString projects() const { return m_adder->projects(); }
    // Lo que se le da al modelo para seguir: las notas del proyecto o, si no hay, el
    // plan que quede a medias. Vacío si no hay nada, o si `sent` (lo que ya tiene
    // delante lo lleva) y nadie ha cambiado el fichero por su cuenta. El plan suelto,
    // solo si la conversación está compactada: si no, lo tiene en ella.
    QString context(bool sent, bool compacted, int maxChars);
    static QString contextStart() { return QStringLiteral("[Your plan and notes"); }

private:
    void savePlan();

    Desk* m_desk;
    const PlanTool* m_plan;
    About m_about;
    ProjectNotes m_notes;
    DeskAdder* m_adder;
    NoteTool* m_noter;
    bool m_planChanged = false;
    // Lo que el modelo sabe que hay en el fichero.
    QString m_known;
};

}
