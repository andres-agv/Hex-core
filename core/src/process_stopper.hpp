#pragma once

// Parar algo que Hex lanzó suelto, con todo lo que haya abierto, y saber cuándo
// ha acabado de verdad. En Linux se le pide (SIGTERM) y, si a los tres segundos
// queda alguien suyo, se le obliga (SIGKILL): un script puede no hacer caso de lo
// primero, y entonces muere el `sh` de fuera y lo de dentro sigue. En Windows,
// `taskkill` con todo lo suyo. Nada de esto espera: se pregunta con `over` cada
// poco, para no parar la ventana.
//
// Suyos son los de su grupo y los que llevan su marca en el entorno, estén en el
// grupo que estén (un `setsid`). Se escapa quien se limpie el entorno y además
// cambie de grupo.

#include <QElapsedTimer>
#include <QList>

#include "background_command.hpp"

namespace hexcore::detail {

class ProcessStopper {
public:
    // Cuánto se le deja para acabar por las buenas.
    static constexpr int kGraceMs = 3000;

    // Le pide ya que acabe. Con `begun`: si ese número es ya de otro, no se toca.
    explicit ProcessStopper(const BackgroundTask& task);

    // Si ya no queda nadie. Si se le acabó el tiempo, le obliga (y lo repite).
    bool over();

private:
    void end(bool force);

    BackgroundTask m_task;
    // Los que había la última vez que se buscó: mientras viva uno no hace falta
    // volver a recorrer todos los procesos.
    QList<BackgroundTask> m_left;
    bool m_forced = false;
    QElapsedTimer m_since;
};

// En Linux, el grupo de ese proceso, si es suyo y no el de Hex; si no, 0.
qint64 processGroup(qint64 pid);
// Los que siguen vivos de esa tarea (pid, comienzo y grupo de cada uno): él, los
// de su grupo y los que llevan su marca, con el grupo de estos. En Windows, solo él.
QList<BackgroundTask> aliveOf(const BackgroundTask& task);
// Los para a la vez y espera a que no quede ninguno. False si alguno no hubo
// manera. Tarda lo que tarden: nunca en el hilo de la ventana, salvo al cerrar.
bool stopAndWait(const QList<BackgroundTask>& tasks);

}
