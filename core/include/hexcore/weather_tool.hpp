#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QString>

#include "hexcore/chat_tool.hpp"
#include "hexcore/web_client.hpp"

namespace hexcore {

// El tiempo que hace y el que hará en un sitio: la función `weather`. Pregunta
// a Open-Meteo (sin clave ni cuenta) por la misma `WebSource` que el resto de
// la web, así que solo sale a Internet y solo cuando la persona deja usar la
// web: lo que viaja es el nombre del sitio por el que se pregunta.
//
// Son dos peticiones seguidas: dónde está el sitio y, con eso, su pronóstico.
// Al modelo le da el pronóstico en texto y a la persona, en `extra["card"]`,
// una tarjeta con los mismos números (ver `weatherCard`).
class WeatherTool : public ChatTool {
    Q_OBJECT
public:
    explicit WeatherTool(QObject* parent = nullptr);

    // Por dónde se pregunta. Es de quien llama. nullptr: no hay web.
    void setSource(WebSource* web);

    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    // El resultado llega siempre después, por `finished`.
    void run(const ToolCall& call, const ToolContext& context) override;
    void cancel() override;

    // El cielo de un código WMO, en las ocho clases que se dibujan: "clear",
    // "partly", "cloudy", "fog", "drizzle", "rain", "snow" o "storm".
    static QString sky(int code);

private:
    enum class Pending { None, Place, Forecast, Answer };

    void placeFound(const QString& text, const QString& error);
    void forecastRead(const QString& text, const QString& error);
    void deliver(ToolResult result);
    void fail(const QString& why);

    QPointer<WebSource> m_web;
    Pending m_pending = Pending::None;
    ToolCall m_call;
    QString m_key;      // la dirección que se espera
    QString m_day;      // el día pedido, como lo dijo el modelo
    QString m_place;    // el sitio encontrado y dónde está
    QString m_region;
    // Sube con cada llamada y cada `cancel`: lo que llegue de antes no cuenta.
    int m_epoch = 0;
};

}
