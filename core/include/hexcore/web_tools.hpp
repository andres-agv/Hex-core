#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include "hexcore/chat_tool.hpp"
#include "hexcore/tool_calls.hpp"
#include "hexcore/web_client.hpp"

namespace hexcore {

// Las herramientas de la web que el modelo puede usar en el chat: `web_search`
// (buscar), `web_read` (leer una página), `web_download` (ofrecerle a la
// persona un archivo para que lo guarde: el archivo no se baja hasta que ella
// lo pide y elige dónde) y `web_open` (abrirle una página al lado de la
// conversación: la ve ella, no el modelo). Las ejecuta sobre una `WebSource`, una cada vez. Lo
// que devuelven es contenido ajeno: se le da al modelo como datos, y así se lo
// dicen las instrucciones del chat.
class WebTools : public ChatTool {
    Q_OBJECT
public:
    explicit WebTools(QObject* parent = nullptr);

    // De dónde se busca y se lee. Es de quien llama. nullptr: no hay web.
    void setSource(WebSource* web);
    WebSource* source() const { return m_web; }

    // Las cuatro funciones, su párrafo del mensaje de sistema y lo que se ve
    // mientras trabajan (ver ChatTool).
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    ToolActivity preparing(const ToolCall& partial) const override;
    ToolActivity reading(const QList<ToolCall>& calls) const override;
    QString unavailable() const override;

    // Como `run(call, maxChars)`, con lo que cabe en el turno (`room`), hasta
    // 10.000 caracteres; si no caben 1.000, la página no se lee y se le dice
    // al modelo que conteste con lo que tiene.
    void run(const ToolCall& call, const ToolContext& context) override;
    // Ejecuta una llamada. `maxChars`: cuánto texto de una página cabe. El
    // resultado llega siempre después, por `finished`, nunca dentro de `run`.
    // Una llamada que no se puede hacer (herramienta desconocida, argumentos
    // que faltan) también llega por ahí, con el error explicado para el modelo.
    void run(const ToolCall& call, int maxChars);
    // Olvida la llamada en curso: su resultado ya no llega.
    void cancel() override;
    // Con cada mensaje de la persona, sus búsquedas vuelven a cero.
    void beginMessage() override { m_searches.clear(); }
    bool busy() const { return m_pending != Pending::None; }

private:
    enum class Pending { None, Search, Read, Inspect, Answer };

    void deliver(ToolResult result);
    void fail(const QString& why);

    QPointer<WebSource> m_web;
    Pending m_pending = Pending::None;
    ToolCall m_call;
    QString m_key;        // la consulta o la dirección que se espera
    int m_maxChars = 0;
    // Las búsquedas ya hechas en este mensaje, para no repetirlas ni pasar del tope.
    QStringList m_searches;
    // Sube con cada llamada y cada `cancel`: lo que llegue de antes no cuenta.
    int m_epoch = 0;
};

}
