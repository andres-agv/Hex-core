#pragma once

#include <QList>
#include <QString>

namespace hexcore {

// Cómo está el equipo ahora: lo que el agente lee para contestar «¿por qué va
// lento?». Lo que no se sabe va a -1 (o vacío).
struct SystemStats {
    QString os;
    QString cpuName;
    int threads = 0;
    // Lo que usa el procesador entero en el rato medido, de 0 a 100.
    double cpuPercent = -1;
    qint64 memoryTotal = 0;
    qint64 memoryUsed = 0;
    // Solo Linux: el swap. En Windows el archivo de paginación no se cuenta.
    qint64 swapTotal = -1;
    qint64 swapUsed = -1;
    qint64 uptimeSeconds = -1;
    bool hasBattery = false;
    int batteryPercent = -1;
    bool pluggedIn = false;
    bool charging = false;
    int batteryMinutesLeft = -1;
};

// Un programa en marcha, con todos sus procesos juntos (Chrome son decenas).
struct ProgramLoad {
    // El ejecutable: «chrome.exe».
    QString name;
    int processes = 0;
    // Memoria propia de sus procesos (la privada en Windows, la residente en
    // Linux), en bytes.
    qint64 memory = 0;
    // Lo que usó del procesador en el rato medido, sobre el total del equipo
    // (todos sus hilos): de 0 a 100.
    double cpuPercent = 0;
};

struct SystemSnapshot {
    SystemStats stats;
    QList<ProgramLoad> programs;
};

// Mide durante `sampleMs` (lo que usa el procesador sale de dos lecturas
// separadas ese rato). En Windows con las funciones del sistema y en Linux con
// /proc y /sys; en otros, casi todo sin saber. Bloquea: fuera de la ventana.
SystemSnapshot takeSnapshot(int sampleMs);

}
