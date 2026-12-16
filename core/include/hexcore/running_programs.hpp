#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace hexcore {

// Un programa en marcha en este equipo.
struct RunningProgram {
    qint64 pid = 0;
    // «godot-ai.exe»
    QString name;
    // Su ejecutable, si se sabe.
    QString path;
    // Cuándo arrancó, en la unidad del sistema (solo para comparar); 0 si no
    // se sabe. Con el número, dice qué proceso es: el número solo se reutiliza.
    qint64 started = 0;
    bool operator==(const RunningProgram&) const = default;
};

// Los programas que tienen abierto alguno de estos ficheros o algo de dentro
// de estas carpetas (también como su ejecutable o una biblioteca cargada). En
// Windows lo dice el Gestor de reinicio del sistema (Restart Manager), mirando
// hasta unos miles de ficheros de cada carpeta; en Linux, /proc. En los demás
// sistemas, ninguno. Para que el modelo diga quién no deja borrar algo, en vez
// de inventárselo (2026-12-12: «un .venv activo», y era el conector godot-ai).
QList<RunningProgram> programsUsing(const QStringList& paths);

// Todos los programas en marcha que se dejan ver, para buscarlos por nombre.
QList<RunningProgram> runningPrograms();

// El programa con ese número, si sigue en marcha.
bool runningProgram(qint64 pid, RunningProgram* program);

// Si `now`, lo que hay ahora con ese número, sigue siendo el programa que se
// vio en `seen`: mismo nombre, misma ruta y mismo arranque (si se saben los
// dos). Entre preguntar y el sí pasan minutos, y el número de un proceso que
// acabó se le da a otro.
bool sameProgram(const RunningProgram& seen, const RunningProgram& now);

// Por qué no se debe cerrar: Hex mismo o su motor, lo del sistema operativo o
// lo de otro usuario. Vacío si se puede.
QString closeRefusal(const RunningProgram& program);

// Lo cierra: primero le pide que se cierre (sus ventanas; SIGTERM en Linux) y,
// si a los pocos segundos sigue, lo termina. false y el porqué si no pudo.
bool closeProgram(const RunningProgram& program, QString* why);

// «godot-ai.exe (pid 21532), python.exe (pid 28208)», para el modelo.
QString programList(const QList<RunningProgram>& programs);

}
