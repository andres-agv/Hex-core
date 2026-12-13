#pragma once

#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>

#include "hexcore/chat_tool.hpp"

namespace hexcore {

// Una herramienta que cambia algo en el equipo y por eso pregunta antes: el
// vaivén es siempre el mismo y va aquí. `run` prepara la llamada (comprobar,
// medir) en un hilo aparte y, si vale, le enseña a la persona lo que haría
// (`permissionNeeded`); con su sí (`permit`) lo hace, también aparte, y
// entrega el resultado. Con su no, o al parar el turno, no se hace nada.
// Quien hereda dice qué se pregunta (`prepare`) y qué se hace (`perform`).
//
// Quien hereda llama a `stopWork()` en su destructor: `prepare` y `perform`
// corren en otro hilo y leen sus miembros, que se destruyen antes de que
// llegue el destructor de esta clase. Sin eso, salir de Hex con una de estas
// trabajando la deja leyendo datos ya destruidos.
class ConfirmedTool : public ChatTool {
    Q_OBJECT
public:
    explicit ConfirmedTool(QObject* parent = nullptr);
    ~ConfirmedTool() override;

    void run(const ToolCall& call, const ToolContext& context) final;
    void permit(bool allowed) final;
    void cancel() override;
    bool performing() const override { return m_performing; }
    void wrapUp() override;

protected:
    // Pide parar al trabajo en curso y espera a que acabe. Lo empezado se
    // termina o se deshace (lo decide `perform` mirando `Work::stop`).
    void stopWork();

    // Lo que tiene a mano el trabajo mientras corre, en su hilo.
    struct Work {
        // Se pone a true si el turno se para: lo largo debe mirarlo y dejarlo.
        std::shared_ptr<std::atomic_bool> stop;
        // Dice por dónde va (la línea de actividad de la respuesta).
        std::function<void(const QString&)> say;
    };
    // En su hilo. Comprueba la llamada y rellena lo que se le pregunta a la
    // persona; false y el porqué (el texto que lee el modelo) si no procede.
    virtual bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) = 0;
    // En su hilo, ya con el sí. Devuelve lo que lee el modelo; `failed` si no
    // se hizo nada de lo pedido.
    virtual QString perform(const ToolCall& call, const Work& work, bool* failed) = 0;
    // Lo que lee el modelo si la persona dice que no.
    virtual QString declined() const;
    // El tipo de la línea de actividad (el icono).
    virtual QString activityKind() const { return QStringLiteral("disk"); }

private:
    QThreadPool m_pool;
    quint64 m_run = 0;
    std::shared_ptr<std::atomic_bool> m_stop;
    ToolCall m_call;
    bool m_waiting = false;
    bool m_performing = false;
};

}
