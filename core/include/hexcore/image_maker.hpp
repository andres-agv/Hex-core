#pragma once

#include <QJsonObject>
#include <QObject>
#include <QSize>
#include <QString>
#include <QVariantMap>

#include "hexcore/chat_tool.hpp"
#include "hexcore/runtime_client.hpp"
#include "hexcore/tool_calls.hpp"

namespace hexcore {

class ConversationStore;

// Las imágenes que pide el modelo de texto con `create_image`: el motor con el
// modelo de imagen (su propio `RuntimeClient`), la petición (tamaño, semilla,
// editar la última, fondo transparente), los reintentos más pequeños cuando
// no cabe en la tarjeta, guardar el PNG y el resultado para el modelo.
//
// No sabe nada del modelo de texto ni de la conversación: cuando los dos
// modelos no caben a la vez pide sitio (`roomNeeded`) y espera a que la sesión
// cierre el de texto y se lo diga (`roomMade`); al terminar entrega el
// resultado (`finished`) diciendo si el de texto se cerró, para que la sesión
// lo vuelva a cargar antes de dárselo al modelo. Lo que se ve mientras tanto
// sale por `activity` (el texto de la actividad) y por `pending` (el hueco de
// la imagen, con su forma y su avance).
class ImageMaker : public QObject {
    Q_OBJECT
public:
    // Lo que hace falta para una imagen, además de la llamada.
    struct Request {
        ToolCall call;
        QString runtimePath;      // el motor con que se lanza el de imagen
        QString textModelPath;    // el de texto, para saber si caben los dos
        double vramGb = 0;        // la VRAM de la tarjeta; 0 si no se sabe
        bool textRunning = false; // el motor de texto está en marcha
        QString userText;         // lo que pidió la persona, para los detalles
        int said = 0;             // lo que el modelo llevaba dicho en el turno
    };

    explicit ImageMaker(QObject* parent = nullptr);

    // El .hnf del modelo de imagen. Cambiarlo cierra el motor si no trabaja.
    void setModel(const QString& path);
    QString model() const { return m_modelPath; }
    // Dónde se guardan las imágenes con la conversación; sin almacén, en la
    // carpeta temporal.
    void setStore(ConversationStore* store) { m_store = store; }
    // Si hay que cerrar el modelo de texto para cargar el de imagen.
    bool needsSwap(const QString& textModelPath, double vramGb) const;
    RuntimeClient& runtime() { return m_runtime; }

    // Hay una imagen en curso (o se está cerrando su motor).
    bool busy() const { return m_phase != Phase::None; }
    // Espera a que la sesión cierre el modelo de texto.
    bool waitingForRoom() const { return m_phase == Phase::Parking; }

    // Empieza la imagen. Devuelve el error para el modelo si no se puede;
    // vacío si ya está en marcha (el resultado llega por `finished`).
    QString begin(const Request& request);
    // El modelo de texto ya se cerró: sigue la imagen.
    void roomMade();
    // La persona paró: se cancela en el motor, o en cuanto llegue a él.
    void cancel();
    // Cierra el motor de imagen si no está trabajando.
    void close();

    // El hueco de la imagen que se está creando, para la vista; vacío si no hay.
    QVariantMap pending() const { return m_pending; }
    // Lo que la vista enseña de una imagen guardada en una vuelta.
    QVariantMap label(const QJsonObject& image) const;
    // La última imagen de la conversación, la que se cambia con `edit`.
    void setLastImage(const QJsonObject& image);
    void forgetLastImage();
    // En la conversación ya hay una imagen creada.
    bool hasLastImage() const { return !m_lastPath.isEmpty(); }

signals:
    // Empezó o acabó de trabajar (`busy`).
    void busyChanged();
    void activity(const QString& text);
    void pendingChanged();
    // Una imagen nueva, ya guardada: lo que enseña la vista.
    void created(const QVariantMap& label);
    // Los dos modelos no caben: que la sesión cierre el de texto.
    void roomNeeded();
    // Terminó, bien o mal. `textClosed`: el de texto se cerró para hacerla.
    void finished(const hexcore::ToolResult& result, bool textClosed);

private:
    // Esperando sitio, cargando el modelo, generando o cerrando el motor.
    enum class Phase { None, Parking, Loading, Generating, Closing };

    void setPhase(Phase phase);
    void start();
    void launch();
    void sendRequest();
    QSize lastSize() const;
    void done(const QString& id, const QJsonObject& event, const QByteArray& rgb);
    void fail(const QString& why, bool cancelled = false, bool memory = false);
    void finish(const ToolResult& result);
    void engineLost(const QString& why);

    RuntimeClient m_runtime;
    ConversationStore* m_store = nullptr;
    QString m_modelPath;
    Phase m_phase = Phase::None;
    Request m_request;
    bool m_cancelled = false;
    bool m_swap = false;           // el de texto se cerró para esta imagen
    bool m_retried = false;        // ya se reintentó tras `insufficient_vram`
    double m_shrink = 1.0;         // fracción de píxeles, si no cabía más grande
    bool m_capped = false;         // se pidió más de lo que el modelo pinta de una vez
    QSize m_sentSize;              // el tamaño pedido al motor la última vez
    QJsonObject m_params;          // la petición `image`, sin `type` ni id
    bool m_edit = false;
    QString m_aspect;
    bool m_transparent = false;    // se pidió fondo transparente
    QString m_resolution;          // vacía: la normal; "low", "high" o "max"
    QString m_requestId;
    ToolResult m_result;           // lo que se entrega al cerrar el motor
    QVariantMap m_pending;
    QString m_lastPath;
    QJsonObject m_last;
};

}
