#include "hexcore/gpu_info.hpp"

#ifdef Q_OS_WIN
#include <windows.h>
#include <dxgi.h>
#else
#include <QDir>
#include <QFile>
#include <QProcess>
#endif

#include <QStringList>

namespace hexcore {

GpuInfo bestOfNvidiaSmi(const QString& output) {
    GpuInfo best;
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        // El nombre puede llevar comas: la memoria es lo de detrás de la última.
        const qsizetype comma = line.lastIndexOf(QLatin1Char(','));
        if (comma < 0)
            continue;
        const qint64 vram = line.mid(comma + 1).trimmed().toLongLong() * 1024 * 1024;
        if (vram > best.vramBytes) {
            best.vramBytes = vram;
            best.name = line.left(comma).trimmed();
        }
    }
    return best;
}

#ifdef Q_OS_WIN

GpuInfo detectGpu() {
    GpuInfo best;
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
        return best;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            const qint64 vram = qint64(desc.DedicatedVideoMemory);
            if (vram > best.vramBytes) {
                best.vramBytes = vram;
                best.name = QString::fromWCharArray(desc.Description).trimmed();
            }
        }
        adapter->Release();
    }
    factory->Release();
    return best;
}

#else

GpuInfo detectGpu() {
    GpuInfo best;
    // NVIDIA: «nombre, MiB» por tarjeta.
    QProcess smi;
    smi.start(QStringLiteral("nvidia-smi"),
              {QStringLiteral("--query-gpu=name,memory.total"), QStringLiteral("--format=csv,noheader,nounits")});
    if (smi.waitForFinished(3000) && smi.exitStatus() == QProcess::NormalExit && smi.exitCode() == 0) {
        best = bestOfNvidiaSmi(QString::fromUtf8(smi.readAllStandardOutput()));
        if (best.vramBytes > 0)
            return best;
    } else {
        smi.kill();
        smi.waitForFinished(500);
    }
    // AMD: el controlador amdgpu deja la VRAM en bytes.
    const QStringList cards = QDir(QStringLiteral("/sys/class/drm")).entryList({QStringLiteral("card?")}, QDir::Dirs);
    for (const QString& card : cards) {
        QFile total(QStringLiteral("/sys/class/drm/%1/device/mem_info_vram_total").arg(card));
        if (!total.open(QIODevice::ReadOnly))
            continue;
        const qint64 vram = total.readAll().trimmed().toLongLong();
        if (vram > best.vramBytes) {
            best.vramBytes = vram;
            QFile product(QStringLiteral("/sys/class/drm/%1/device/product_name").arg(card));
            best.name = product.open(QIODevice::ReadOnly) ? QString::fromUtf8(product.readAll()).trimmed()
                                                          : QStringLiteral("AMD");
        }
    }
    return best;
}

#endif

}
