#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include "hexcore/tool_calls.hpp"
#include "hexcore/web_client.hpp"

namespace hexcore {

// Lo que devuelve una herramienta: el texto que lee el modelo y, si se leyó una
// página, su dirección y su título, para enseñarla como fuente; si se ofreció un
// archivo, lo que se sabe de él, para ponerlo con la respuesta.
struct ToolResult {
    QString callId;
    QString name;
    QString text;
    QString url;
    QString title;
    bool failed = false;
    // Hex no la ejecutó a propósito (no hacía falta): no sale entre las
    // herramientas usadas.
    bool declined = false;
    qint64 ms = 0;          // lo que tardó, puesto por ChatSession
    bool offered = false;   // `file` es un archivo ofrecido a la persona
    WebFile file;
    // Un documento creado (`create_document`): `name` (el del fichero), `format`,
    // `title` y `content` (el Markdown). Se guarda así y se escribe cuando la
    // persona lo pide.
    QJsonObject document;
    // Una imagen creada (`create_image`): `file` y lo que se usó para hacerla
    // (`prompt`, `seed`, `width`, `height`, `steps`, `model`, `ms`, `edited`,
    // `request`). Se guarda así con la respuesta.
    QJsonObject image;
};

// Las herramientas de la web que el modelo puede usar en el chat: `web_search`
// (buscar), `web_read` (leer una página) y `web_download` (ofrecerle a la
// persona un archivo para que lo guarde: el archivo no se baja hasta que ella
// lo pide y elige dónde). Las ejecuta sobre una `WebSource`, una cada vez. Lo
// que devuelven es contenido ajeno: se le da al modelo como datos, y así se lo
// dicen las instrucciones del chat.
class WebTools : public QObject {
    Q_OBJECT
public:
    explicit WebTools(QObject* parent = nullptr);

    // De dónde se busca y se lee. Es de quien llama. nullptr: no hay web.
    void setSource(WebSource* web);
    WebSource* source() const { return m_web; }

    // Las herramientas como las reciben las plantillas de chat (`tools`), al
    // estilo de OpenAI: nombre, descripción y parámetros en JSON Schema.
    static QJsonArray declarations();
    // Lo que se está haciendo con esa llamada, para la persona.
    static QString activity(const ToolCall& call);

    // Ejecuta una llamada. `maxChars`: cuánto texto de una página cabe. El
    // resultado llega siempre después, por `finished`, nunca dentro de `run`.
    // Una llamada que no se puede hacer (herramienta desconocida, argumentos
    // que faltan) también llega por ahí, con el error explicado para el modelo.
    void run(const ToolCall& call, int maxChars);
    // Olvida la llamada en curso: su resultado ya no llega.
    void cancel();
    bool busy() const { return m_pending != Pending::None; }

signals:
    void finished(const hexcore::ToolResult& result);

private:
    enum class Pending { None, Search, Read, Inspect, Answer };

    void deliver(ToolResult result);
    void fail(const QString& why);

    QPointer<WebSource> m_web;
    Pending m_pending = Pending::None;
    ToolCall m_call;
    QString m_key;        // la consulta o la dirección que se espera
    int m_maxChars = 0;
    // Sube con cada llamada y cada `cancel`: lo que llegue de antes no cuenta.
    int m_epoch = 0;
};

}
