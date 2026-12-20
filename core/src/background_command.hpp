#pragma once

// Lo que `run_command` deja en marcha (`background`): un servidor, un programa
// con ventana, algo que no acaba solo. Se lanza suelto, sin esperar a que
// acabe; su salida va a un fichero. Hex se acuerda de los que lanzó y, al
// cerrarse, los para con todo lo que hayan abierto.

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
};

// Lo lanza en `folder` (vacío: la carpeta personal), con lo que escriba por
// la salida normal al final de `log` (quien llama junta ahí los errores).
// `command` es cómo se enseña. Devuelve su número de proceso, o 0 con el
// porqué en `error`.
qint64 startInBackground(const QString& program, const QStringList& arguments, const QString& folder,
                         const QString& log, const QString& command, QString* error);
// Los lanzados que siguen en marcha, del más antiguo al más nuevo (los que ya
// acabaron se olvidan).
QList<BackgroundTask> runningInBackground();
// Si sigue en marcha.
bool backgroundAlive(qint64 pid);
// Lo para con todo lo que haya abierto.
void stopInBackground(qint64 pid);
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
