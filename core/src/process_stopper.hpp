#pragma once

// Parar algo que Hex lanzó suelto, con todo lo que haya abierto, y saber cuándo
// ha acabado de verdad. En Linux se le pide (SIGTERM) y, si a los tres segundos
// queda alguien de su grupo, se le obliga (SIGKILL): un script puede no hacer
// caso de lo primero, y entonces muere el `sh` de fuera y lo de dentro sigue. En
// Windows, `taskkill` con todo lo suyo. Nada de esto espera: se pregunta con
// `over` cada poco, para no parar la ventana.

#include <QElapsedTimer>
#include <QList>

namespace hexcore::detail {

class ProcessStopper {
public:
    // Cuánto se le deja para acabar por las buenas.
    static constexpr int kGraceMs = 3000;

    // Le pide ya que acabe.
    explicit ProcessStopper(qint64 pid);

    // Si ya no queda nadie. Si se le acabó el tiempo, le obliga (y lo repite).
    bool over();

private:
    void end(bool force);
    bool anyoneLeft() const;

    qint64 m_pid;
    // Cuándo empezó: su número puede pasar a otro en cuanto muera.
    qint64 m_begun;
    // Su grupo, cogido antes de parar nada: muerto el primero, ya no se sabe.
    qint64 m_group;
    bool m_forced = false;
    QElapsedTimer m_since;
};

// En Linux, el grupo de ese proceso, si es suyo y no el de Hex; si no, 0.
qint64 processGroup(qint64 pid);
// Si queda alguien vivo en el grupo (un zombi no cuenta).
bool groupAlive(qint64 group);
// Los para a la vez y espera a que no quede ninguno. False si alguno no hubo
// manera. Tarda lo que tarden: nunca en el hilo de la ventana, salvo al cerrar.
bool stopAndWait(const QList<qint64>& pids);

}
