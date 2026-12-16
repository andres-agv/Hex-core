#pragma once

#include <functional>

#include "hexcore/async_tool.hpp"
#include "hexcore/gpu_info.hpp"
#include "hexcore/system_stats.hpp"

namespace hexcore {

// Cómo está el equipo, para el modo agente: `system_status` mide un segundo y
// dice el sistema, el procesador y lo que se usa de él, la memoria, la gráfica,
// la batería y los programas que más memoria y procesador gastan (con todos sus
// procesos juntos). Solo lee: va puesta de entrada. Para «¿por qué va lento?»:
// lo que se puede cerrar lo cierra `close_programs`, por su nombre y con
// permiso. Sin temperaturas (en Windows piden ser administrador).
class SystemMonitor : public AsyncTool {
    Q_OBJECT
public:
    using Sampler = std::function<SystemSnapshot()>;

    explicit SystemMonitor(QObject* parent = nullptr);
    ~SystemMonitor() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    // Cada vez mide lo de ese momento.
    bool repeatable(const ToolCall&) const override { return true; }

    void run(const ToolCall& call, const ToolContext& context) override;

    // Las pruebas ponen otra medida y otra gráfica.
    void setSampler(Sampler sampler) { m_sampler = std::move(sampler); }
    void setGpu(const GpuInfo& gpu) {
        m_gpu = gpu;
        m_gpuKnown = true;
    }

    // Lo que lee el modelo de una medida.
    static QString describe(const SystemSnapshot& snapshot, const GpuInfo& gpu);

private:
    Sampler m_sampler;
    GpuInfo m_gpu;
    bool m_gpuKnown = false;
};

}
