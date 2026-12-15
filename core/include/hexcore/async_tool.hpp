#pragma once

#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>

#include "hexcore/chat_tool.hpp"

namespace hexcore {

// Una herramienta cuyo trabajo tarda (recorrer un disco, leer un fichero) y
// por eso corre en un hilo aparte: el hilo, la señal de parar y el no entregar
// lo de una llamada ya cancelada son siempre iguales y van aquí.
//
// Quien hereda llama a `stopWork()` en su destructor: el trabajo corre en otro
// hilo y lee sus miembros, que se destruyen antes de que llegue el destructor
// de esta clase.
class AsyncTool : public ChatTool {
    Q_OBJECT
public:
    explicit AsyncTool(QObject* parent = nullptr);
    ~AsyncTool() override;

    // Olvida la llamada en curso: se le pide parar y lo que entregue ya no llega.
    void cancel() override;

protected:
    // Se pone a true cuando la llamada se cancela: lo largo debe mirarlo.
    using Stop = std::shared_ptr<std::atomic_bool>;
    // Lleva algo de vuelta al hilo de la herramienta, y solo lo hace si la
    // llamada con la que se pidió (`backToTool`) sigue siendo la de ahora.
    using Back = std::function<void(std::function<void()>)>;

    // Empieza una llamada: cancela la anterior y da la señal de parar de esta.
    Stop begin();
    // La señal de la llamada en curso, para una segunda fase de la misma.
    Stop stop() const { return m_stop; }
    // Para la llamada en curso. Se pide en el hilo de la herramienta.
    Back backToTool();
    // Corre `job` en el hilo de trabajo (uno: las llamadas van en fila).
    void work(std::function<void()> job);
    // Pide parar sin olvidar la llamada: su resultado sigue llegando.
    void askStop();
    // Cancela y espera a que el hilo acabe.
    void stopWork();

private:
    QThreadPool m_pool;
    quint64 m_run = 0;
    Stop m_stop;
};

}
