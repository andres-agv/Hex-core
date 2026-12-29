#pragma once

// Lo que `run_command` deja en marcha (`background`): un servidor, un programa
// con ventana, algo que no acaba solo. Se lanza suelto, sin esperar a que
// acabe; su salida va a un fichero. Hex se acuerda de los que lanzó y, al
// cerrarse, los para con todo lo que hayan abierto.

#include <optional>

#include <QDateTime>
#include <QList>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace hexcore::detail {

// Lo que sigue en marcha, para enseñarlo (el lateral) y poder pararlo.
struct BackgroundTask {
    qint64 pid = 0;
    QString command;   // lo que escribió el modelo
    QString log;       // adónde va su salida
    QDateTime started;
    // Lo que sigue lo pone `trackBackground` si falta. Cuándo empezó: su número
    // puede pasar a otro en cuanto muera.
    qint64 begun = 0;
    qint64 group = 0;  // el suyo, en Linux
    // Un identificador único que lleva en su entorno (`kMarkName`) y heredan todos
    // los que abra: así se sabe que son suyos aunque cambien de grupo o Hex se caiga.
    QString mark;
};
inline constexpr char kMarkName[] = "HEX_WATCHER";
QString newMark();

// Lo lanza en `folder` (vacío: la carpeta personal), con lo que escriba por
// la salida normal al final de `log` (quien llama junta ahí los errores).
// `command` es cómo se enseña y `mark`, su marca (vacía: una nueva). Devuelve su
// número de proceso, o 0 con el porqué en `error`.
qint64 startInBackground(const QString& program, const QStringList& arguments, const QString& folder,
                         const QString& log, const QString& command, QString* error, const QString& mark = {});
// El intérprete del sistema y sus argumentos para correr `command`. Con
// `exitFile`, al acabar deja ahí su código (lo que corre suelto no lo devuelve).
QString shellProgram();
QStringList shellArguments(const QString& command, const QString& exitFile = {});
// Uno que ya corría y vuelve a ser cosa de este Hex: al cerrarse, se para.
void trackBackground(const BackgroundTask& task);
// Con qué código acabó uno lanzado con ese fichero de salida, o nada si no lo
// dijo (lo cortó algo de fuera). Solo cuando ya ha acabado.
std::optional<int> exitCodeOf(qint64 pid, const QString& exitFile);
// Cuándo empezó ese proceso, en un número que solo sirve para comparar; 0 si no está.
qint64 processStarted(qint64 pid);
// Si `pid` sigue siendo el proceso que empezó entonces, y no otro que heredó su número.
bool sameProcess(qint64 pid, qint64 started);
// Lo último de un registro, sin partir una letra.
QString logTail(const QString& path, int chars);
// Si sigue en marcha.
bool backgroundAlive(qint64 pid);
// Lo que se sabe de uno que lanzó este Hex; vacío (pid 0) si no es suyo.
BackgroundTask backgroundTask(qint64 pid);
// Ya no queda nada suyo: deja de ser cosa de Hex.
void forgetBackground(qint64 pid);
// Lo para con todo lo que haya abierto y espera a que acabe (ver
// `ProcessStopper`). False si no hubo manera. No en el hilo de la ventana.
bool stopInBackground(qint64 pid);
// Para todos los que se lanzaron y siguen en marcha (al cerrar Hex).
void stopAllInBackground();
// Cómo se para a mano, para decírselo al modelo.
QString stopHint(qint64 pid);
// Cómo esperarlo un rato (menos de lo que tarda un comando en pasar a
// segundo plano), para decírselo al modelo.
QString waitHint(qint64 pid);
// El entorno de lo que lanza el modelo: sin ventanas que pidan cuenta o
// contraseña (git, ante un repositorio que no existe, abría la de elegir
// cuenta de GitHub). Lo que necesite credenciales falla y lo dice.
QProcessEnvironment quietEnvironment();

}
