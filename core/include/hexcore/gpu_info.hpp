#pragma once

#include <QString>

namespace hexcore {

// La tarjeta gráfica de este equipo con más VRAM propia, para recomendar la
// variante de un modelo que quepa. Es orientativo: no dice cuánta está libre.
struct GpuInfo {
    QString name;
    qint64 vramBytes = 0;   // 0 si no se sabe
};

// En Windows la pregunta a DXGI (sin contar el adaptador por software); en
// Linux, a `nvidia-smi` y, si no está, a lo que el controlador amdgpu deja en
// /sys. Sin tarjeta o sin forma de saberlo, vacío.
GpuInfo detectGpu();

// La de más VRAM de lo que contesta `nvidia-smi --query-gpu=name,memory.total
// --format=csv,noheader,nounits`: una línea «nombre, MiB» por tarjeta. Las
// líneas que no se entienden no cuentan.
GpuInfo bestOfNvidiaSmi(const QString& output);

}
