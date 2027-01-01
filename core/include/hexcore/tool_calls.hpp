#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

namespace hexcore {

// Cómo escribe el modelo cargado una llamada a herramienta. Lo anuncia el motor
// en `ready` (campo `tools`), sacado de la plantilla y del tokenizer del HNF:
// el cliente no lo adivina por la familia del modelo.
struct ToolFormat {
    // Cómo van el nombre y los argumentos entre `callOpen` y `callClose`:
    //   "gemma4"    call:nombre{clave:<|"|>texto<|"|>,n:3}
    //   "json"      {"name": "nombre", "arguments": {...}}
    //   "qwen_xml"  <function=nombre><parameter=clave>valor</parameter></function>
    //   "minicpm_xml"  name="nombre"><param name="clave">valor</param>  (MiniCPM5: sus
    //               marcas son `<function` y `</function>`, sin envoltorio; un valor
    //               con <, & o saltos de línea va en <![CDATA[...]]>)
    //   "atem_xml"  <atem:invoke name="nombre"><atem:parameter name="clave">valor</atem:parameter></atem:invoke>
    //               (Muse Glimmer: las marcas son texto corriente, no tokens)
    QString syntax;
    QString callOpen;
    QString callClose;
    // Las marcas de la respuesta de la herramienta, si son tokens del modelo.
    // Un modelo que escribe `responseOpen` tras la llamada se corta con ella.
    QString responseOpen;
    QString responseClose;

    // El modelo llama a herramientas con una sintaxis que este cliente sabe leer.
    bool usable() const;
    // Del campo `tools` de `ready`; vacío si es `null` o falta.
    static ToolFormat fromAnnouncement(const QJsonValue& tools);
};

struct ToolCall {
    QString id;          // lo pone quien la ejecuta; el modelo no lo escribe
    QString name;
    QJsonObject arguments;
};

// Lo que hay en un texto generado: lo que el modelo dijo fuera de las llamadas y
// las llamadas, en orden.
struct ToolCallScan {
    QString text;
    QList<ToolCall> calls;
    // Llamadas cerradas cuyo contenido no se pudo leer.
    int unreadable = 0;
    // El texto acaba dentro de una llamada que aún no se ha cerrado.
    bool open = false;
};

// `final` false: el texto sigue llegando. Lo que haya de una llamada a medio
// escribir (o el principio de su marca de apertura) no sale en `text`.
// La marca de respuesta, si el motor la deja al cortar con ella, tampoco.
ToolCallScan scanToolCalls(const QString& text, const ToolFormat& format, bool final);

// El contenido de una llamada, lo que va entre sus marcas. false si no se entiende.
bool parseToolCall(const QString& body, const QString& syntax, ToolCall* call);

// Un valor escrito como texto que es un objeto o una lista: en JSON, una lista de textos
// como en Python o una de objetos con comillas sin escapar. Si no lo es, el texto.
QJsonValue structuredValue(const QString& value);

// Lo que se ve de una llamada a medio escribir: su nombre, de los de `names` (el
// último que asome), y los argumentos de texto cortos que ya estén cerrados (el
// fichero, lo que se busca). Vale para cualquiera de las sintaxis. Es para
// contarlo, no para ejecutarla.
ToolCall partialToolCall(const QString& text, const QStringList& names);

// Dónde acaba, con su cierre, la llamada con la que empieza `text`; -1 si no se cierra.
qsizetype toolCallEnd(QStringView text, const ToolFormat& format);

// Un texto ajeno que va dentro del prompt (una página, un documento) no puede
// escribir las marcas especiales del modelo: el motor las tomaría por tokens y
// podría cerrar la respuesta de la herramienta y hacerse pasar por la persona.
// A cada una se le mete un espacio. `marks`: las que anuncia el motor; además,
// todo «<|» y «|>», que es como se escriben casi todas.
QString defuseMarks(QString text, const QStringList& marks);

}
