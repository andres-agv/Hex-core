#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "hexcore/tool_calls.hpp"
#include "hexcore/web_client.hpp"

namespace hexcore {

namespace memory {
class MemoryHooks;
}

// Lo que devuelve una herramienta: el texto que lee el modelo y, en `extra`,
// lo que además se le enseña a la persona con la respuesta.
struct ToolResult {
    QString callId;
    QString name;
    QString text;
    bool failed = false;
    // Hex no la ejecutó a propósito (no hacía falta): no sale entre las
    // herramientas usadas.
    bool declined = false;
    qint64 ms = 0;          // lo que tardó, puesto por ChatSession
    // Lo que la llamada deja además del texto. Se guarda tal cual con ella
    // (cada clave, en su entrada de la vuelta) y `ChatSession` lo enseña sin
    // saber qué herramienta lo puso: una nueva (también de un plugin MCP) que
    // ofrezca un archivo solo tiene que rellenar `file`. Las claves que se
    // entienden:
    //   `url` y `title`: una página leída; sale entre las fuentes.
    //   `file`: un archivo ofrecido a la persona, con `url`, `name`, `size`
    //       (bytes, -1 si no se sabe) y `type`; sale con un botón para guardarlo.
    //   `document`: un documento creado, con `name` (el del fichero), `format`,
    //       `title` y `content` (el Markdown); se escribe cuando la persona lo pide.
    //   `image`: una imagen creada, con `file` y lo que se usó para hacerla
    //       (`prompt`, `seed`, `width`, `height`, `steps`, `model`, `ms`,
    //       `edited`, `request`).
    //   `card`: una tarjeta que se enseña con la respuesta, con `kind` (qué
    //       tarjeta es: "weather", "plan", "desk") y sus datos, sin texto que
    //       traducir: quien la pinta pone las palabras en el idioma de la persona.
    //   `show`: la ruta de un fichero del equipo que se le pone delante a la
    //       persona, en el panel lateral de la ventana.
    //   `page`: la dirección de una página que se le abre ahí mismo.
    //   `made`: cambió algo en el equipo sin preguntar (un ZIP nuevo): parar el
    //       turno no lo olvida.
    // Otras claves se guardan igual, para quien las quiera leer después.
    QJsonObject extra;
    // Lo que contestó la persona si la herramienta pidió permiso: `allowed`, el
    // botón que pulsó (`choice`), las rutas (`paths`, hasta 20), cuántas eran
    // (`count`) y el total. Lo pone ChatSession y se guarda con la llamada.
    QJsonObject permission;
};

// Lo que se le enseña a la persona mientras trabaja una herramienta: el texto y
// el icono (`kind`: vacío para el de siempre, "document" o "image").
struct ToolActivity {
    QString text;
    QString kind;
};

// Cómo sale una herramienta en el catálogo del modo agente, donde la persona
// elige cuáles carga cada conversación. `id` vacío: no está en el catálogo
// (las del chat, que son fijas). `changes`: puede cambiar algo en el equipo;
// false, solo lee. `within`: el id de la herramienta de la que cuelga. La
// persona ve una entrada por tema (la que no cuelga de nadie, con su
// interruptor) y debajo, como casillas, las que cuelgan de ella; estas solo
// se pueden cargar con la suya puesta. Por dentro cada una es una
// herramienta aparte.
struct ToolInfo {
    QString id;
    QString title;
    QString summary;
    bool changes = false;
    QString within;
    // El nombre de su icono en la ventana (los de HxIcon).
    QString icon;
};

// Lo que una herramienta que cambia cosas le enseña a la persona antes de
// hacerlo, para que lo permita o no: de cada cosa, `path`, `size` (texto),
// `folder` y `files`; y el total.
struct ToolPermission {
    QVariantList items;
    QString total;
    // Lo que haría no tiene vuelta atrás.
    bool permanent = false;
    // Lo que lee la persona, ya en su idioma: la pregunta (el título), qué
    // va a pasar, y los dos botones.
    QString title;
    QString text;
    QString accept;
    QString decline;
    // Un comando que se ejecutaría tal cual (`run_command`): se enseña entero.
    QString command;
    // Por qué es delicado, ya en su idioma: el aviso en rojo. Vacío si no.
    QString danger;
    // Lo pide como administrador: la ventana del sistema sale en el ordenador.
    bool elevated = false;
    // No hay nada que perder (un comando que no está en rojo ni pide ser
    // administrador, un fichero nuevo): con «Aceptar lo seguro» se hace sin
    // preguntar. Lo demás pregunta siempre.
    bool safe = false;
    // Ya dijo que sí a esto (un fichero de un proyecto que dejó abrir): no se pregunta.
    bool granted = false;
};

// Lo que una herramienta puede saber del turno al ejecutarse.
struct ToolContext {
    // El mensaje de la persona de este turno.
    QString userText;
    // Cuántos caracteres caben ahora en la conversación para lo que devuelva.
    int room = 0;
    // La memoria entre conversaciones, si la hay.
    memory::MemoryHooks* memory = nullptr;
    // Dónde está guardado ese mensaje; 0 si no se guarda.
    qint64 conversation = 0;
    qint64 message = 0;
};

// Una herramienta del chat (o un grupo de ellas que van juntas, como las de la
// web): lo que se le declara al modelo, lo que se le explica en el mensaje de
// sistema, lo que ve la persona mientras trabaja y cómo se ejecuta.
// `ChatSession` solo las reparte: elige las de cada mensaje, pasa cada llamada
// a la suya y le devuelve al modelo lo que contesten. Una herramienta nueva
// (también las de los plugins MCP) es otra clase así, sin tocar el turno.
class ChatTool : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // Su ficha en el catálogo del modo agente, si está en él.
    virtual ToolInfo info() const { return {}; }
    // Las funciones que ofrece, como las reciben las plantillas de chat
    // (`tools`), al estilo de OpenAI: nombre, descripción y parámetros.
    virtual QJsonArray declarations() const = 0;
    // La llamada con cada argumento del tipo que declara la función. Las sintaxis con
    // etiquetas (Qwen, MiniCPM, Glimmer) lo escriben todo como texto, y un "1295" o un
    // "true" sin convertir se leía como si no se hubiera dado. Lo que no cuadra se deja.
    ToolCall typed(ToolCall call) const;
    // Su párrafo en el mensaje de sistema (en inglés, acabado en salto de
    // línea), o nada. Cambiarlo cambia el principio del prompt: el motor
    // reprocesa la conversación entera.
    virtual QString instructions() const { return {}; }
    // Lo que vale también para otras (tool_rules.hpp), cada regla una línea entera. En el
    // mensaje de sistema va delante de los párrafos, y una sola vez aunque la tengan varias.
    virtual QStringList rules() const { return {}; }
    // Lo que se ve mientras el modelo escribe una llamada suya, mientras se
    // ejecuta esa llamada y, tras la vuelta, mientras el modelo sigue.
    virtual ToolActivity writing() const = 0;
    virtual ToolActivity running(const ToolCall& call) const = 0;
    virtual ToolActivity afterwards() const = 0;
    // Lo mismo sabiendo más. `preparing`: la llamada a medio escribir, con su
    // nombre y los argumentos cortos que ya se ven (el fichero). `reading`: las
    // llamadas suyas de la vuelta que acaba de terminar, que es lo que el modelo
    // lee ahora. Lo que digan tiene que ser verdad en ese momento.
    virtual ToolActivity preparing(const ToolCall& partial) const { Q_UNUSED(partial); return writing(); }
    virtual ToolActivity reading(const QList<ToolCall>& calls) const { Q_UNUSED(calls); return afterwards(); }
    // Lo que se le contesta al modelo si la llama sin tenerla en este mensaje.
    virtual QString unavailable() const = 0;

    // Empieza un mensaje de la persona: los topes por mensaje vuelven a cero.
    virtual void beginMessage() {}
    // Si esa llamada, repetida igual en un mismo mensaje, da otra cosa. Las
    // demás no se repiten: se le dice al modelo que use el resultado que tiene.
    virtual bool repeatable(const ToolCall& call) const { Q_UNUSED(call); return false; }
    // Si esa llamada cambia algo: tras ella, volver a mirar lo ya mirado sí da otra cosa.
    virtual bool changes(const ToolCall& call) const { Q_UNUSED(call); return info().changes; }
    // Ejecuta una llamada. El resultado llega por `finished`, con el `callId`
    // y el `name` de la llamada; puede llegar ya dentro de `run`.
    virtual void run(const ToolCall& call, const ToolContext& context) = 0;
    // Olvida la llamada en curso: su resultado ya no llega.
    virtual void cancel() {}
    // La respuesta de la persona a `permissionNeeded`: con true sigue y, con
    // false, entrega que no se le permitió.
    virtual void permit(bool allowed) { Q_UNUSED(allowed); }
    // Ya con el permiso, está cambiando algo en el equipo. Lo empezado no se
    // abandona: parar el turno espera a saber qué se hizo.
    virtual bool performing() const { return false; }
    // Parar sin perder lo hecho: lo largo se deja (o se deshace) en cuanto se
    // pueda y `finished` llega igual, diciendo lo que quedó hecho. Sin nada
    // cambiando, es `cancel`.
    virtual void wrapUp() { cancel(); }

    // Si lo suyo es escribir algo para la persona, que pueden ser muchas llamadas
    // (un proyecto, un fichero cada una): su tope por mensaje es el alto.
    virtual bool builds() const { return false; }

    // Si `name` es una de sus funciones.
    bool handles(const QString& name) const;
    // Los nombres de sus funciones.
    QStringList names() const;

signals:
    void finished(const hexcore::ToolResult& result);
    // A media llamada, si es larga: lo que se le enseña a la persona ahora.
    void activity(const hexcore::ToolActivity& activity);
    // A media llamada: va a cambiar algo y necesita que la persona lo permita.
    // No sigue hasta `permit`.
    void permissionNeeded(const hexcore::ToolPermission& permission);

protected:
    // Un resultado vacío para esa llamada, con su id y su nombre.
    static ToolResult resultFor(const ToolCall& call);
    // Un resultado fallido, con el porqué para el modelo.
    static ToolResult failure(const ToolCall& call, const QString& why);
};

// Las herramientas del chat, en el orden en que se declaran y se explican, y
// cuáles valen en el mensaje en curso. No es dueña de ninguna.
class ToolBox {
public:
    void add(ChatTool* tool) { m_all.append(tool); }
    void remove(ChatTool* tool) {
        m_all.removeOne(tool);
        m_active.removeOne(tool);
    }
    const QList<ChatTool*>& all() const { return m_all; }

    // Las de este mensaje, en el orden de `add` sea cual sea el de `tools`.
    void setActive(const QList<ChatTool*>& tools);
    bool any() const { return !m_active.isEmpty(); }
    bool isActive(const ChatTool* tool) const { return m_active.contains(tool); }

    // Entre todas, la que tiene esa función; nullptr si ninguna.
    ChatTool* find(const QString& name) const;
    // Las declaraciones y los párrafos de las de este mensaje, en orden; delante de los
    // párrafos, las reglas que comparten.
    QJsonArray declarations() const;
    QStringList instructions() const;
    // Los nombres de las funciones de este mensaje, para decírselos al modelo.
    QStringList names() const;
    // Lo que se enseña mientras escribe una llamada, de la que se nombra en lo
    // escrito hasta ahora; vacío si aún no se ve cuál es.
    ToolActivity writing(const QString& partial) const;

private:
    QList<ChatTool*> m_all;
    QList<const ChatTool*> m_active;
};

}
