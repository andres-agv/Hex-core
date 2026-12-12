#pragma once

#include <QThreadPool>

#include <atomic>
#include <memory>

#include "hexcore/chat_tool.hpp"

namespace hexcore {

// Qué clase de disco es el de una ruta: "fixed" (interno), "removable" (un
// USB, una tarjeta, un disco externo), "network" (una carpeta de red) u
// "optical". Importa porque fuera de los internos no hay papelera: lo que se
// manda a ella se borraría del todo.
QString driveKind(const QString& path);

// Las carpetas de la persona en este equipo con su ruta de verdad, para las
// instrucciones del modelo: en Windows «Imágenes» es `Pictures`, y el modelo,
// sin saberlo, creaba una carpeta `imagenes` nueva.
QString personFolders();

// Mirar el disco de este equipo, para el modo agente: `disk_overview` (los
// discos, lo que les queda libre y las carpetas de siempre), `folder_sizes`
// (qué ocupa sitio dentro de una carpeta) y `find_files` (ficheros por nombre,
// tamaño o antigüedad). Solo leen nombres, tamaños y fechas: no abren, cambian
// ni borran nada.
//
// Un recorrido puede ser largo (un disco entero son minutos): se hace en otro
// hilo, diciendo por `activity` cuántos ficheros lleva, con un tope de tiempo.
// Pasado el tope devuelve lo que lleva y dice que está a medias. Medir una
// carpeta da también las carpetas de más abajo donde están los ficheros gordos.
// No sigue enlaces ni uniones de carpetas: contarían dos veces o darían vueltas.
class DiskExplorer : public ChatTool {
    Q_OBJECT
public:
    explicit DiskExplorer(QObject* parent = nullptr);
    ~DiskExplorer() override;

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;

    void run(const ToolCall& call, const ToolContext& context) override;
    void cancel() override;

    // Cuánto puede durar un recorrido, en milisegundos.
    void setBudgetMs(int ms) { m_budgetMs = ms; }

private:
    QThreadPool m_pool;
    // La llamada en curso: su número (una cancelada ya no entrega) y la señal
    // para que su hilo deje de recorrer.
    quint64 m_run = 0;
    std::shared_ptr<std::atomic_bool> m_stop;
    int m_budgetMs = 240000;
};

}
