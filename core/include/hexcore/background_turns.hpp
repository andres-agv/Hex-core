#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include "hexcore/runtime_client.hpp"

namespace hexcore {

// Los turnos de fondo (los de la memoria), en una sesión auxiliar del motor
// («aux») para no tocar el KV de la conversación. Uno a la vez.
//
// Escucha al motor por su cuenta y solo atiende a sus propios ids. Cuándo se
// puede lanzar uno, con qué prompt y cuándo apartarlo lo decide `ChatSession`,
// que es quien sabe si la persona está escribiendo o el motor está soltado.
class BackgroundTurns : public QObject {
    Q_OBJECT
public:
    explicit BackgroundTurns(RuntimeClient& runtime, QObject* parent = nullptr);

    // Arranca otro motor: su sesión auxiliar aún no existe. Lo que estuviera en
    // marcha se aparta sin cancelarlo (aquel motor ya no está).
    void engineStarted();
    // Sin turno en marcha, y el motor no dijo que no tiene sitio para la sesión.
    bool idle() const { return m_id.isEmpty() && !m_unavailable; }
    // `prompt`, ya formateado con la plantilla del modelo. `startsOpen`: acaba
    // dejando abierto el razonamiento. `sessionLength`: tope de la sesión
    // auxiliar, que no necesita la ventana entera (su KV cuesta VRAM).
    // Devuelve el id del turno.
    QString run(const QString& prompt, int maxTokens, int thinkingTokens, bool startsOpen, int sessionLength);
    // Aparta el turno en marcha, si lo hay, y avisa con `failed(…, yielded)`.
    // `cancelInEngine`: además se cancela en el motor.
    void drop(bool cancelInEngine);

signals:
    void finished(const QString& id, const QString& answer);
    // `yielded`: se apartó para dejar paso; se puede repetir sin gastar intento.
    void failed(const QString& id, const QString& reason, bool yielded);

private:
    RuntimeClient& m_runtime;
    QString m_id;            // el turno en marcha
    QString m_openId;        // la petición que abre la sesión auxiliar
    bool m_session = false;  // ya se pidió abrirla a este motor
    bool m_unavailable = false;  // este motor no puede abrirla (sin VRAM)
    bool m_startsOpen = false;
    QStringList m_cancelled;     // cancelados antes de que el motor los activara
};

}
