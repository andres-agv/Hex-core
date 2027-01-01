#pragma once

#include "hexcore/confirmed_tool.hpp"

namespace hexcore {

// Un comando del sistema, para el modo agente: `run_command`. El modelo lo
// propone y la persona lo ve tal cual en la tarjeta del permiso, con su botón
// ▶; no corre nada hasta que lo pulsa. En Windows va por PowerShell y en Linux
// por sh. Corre en `folder` (si no, la carpeta personal); con `background` se
// deja en marcha (un servidor, un programa con ventana) y el modelo recibe lo
// que lleva escrito a los pocos segundos y cómo pararlo. Con `admin` lo eleva el propio sistema (la ventana de Windows que
// pide permiso, o pkexec con su contraseña): Hex nunca ve ni pide contraseñas,
// y `sudo` o `-Verb RunAs` dentro del comando se rechazan. La salida se va
// guardando en un fichero (en %TEMP%/hex-commands) y queda en el chat como una
// ficha que se despliega, con el comando y su salida; el modelo lee el código
// de salida y el final de la salida. Lo que puede
// borrar o cambiar mucho, o toca lo de Hex, sale marcado en rojo. Tema propio,
// "Comandos": cambia cosas, así que viene quitado.
class CommandRunner : public ConfirmedTool {
    Q_OBJECT
public:
    explicit CommandRunner(QObject* parent = nullptr);
    // Al irse (al cerrar Hex) para lo que dejó en marcha.
    ~CommandRunner() override;

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool repeatable(const ToolCall&) const override { return true; }

    // Por qué un comando es delicado (para el aviso en rojo), o vacío.
    static QString danger(const QString& command);
    // Instala programas o abre una dirección de Internet: no es delicado, pero se pregunta
    // siempre, también con «Aceptar lo seguro», como `install_program`.
    static bool installs(const QString& command);
    // Por qué no se propone así (lo que lee el modelo), o vacío.
    static QString refusal(const QString& command);

    // Dónde se escriben las salidas; las pruebas ponen otra carpeta.
    void setLogFolder(const QString& folder) { m_logFolder = folder; }

signals:
    // Un comando se queda en marcha cuando el turno sigue: se apunta con los
    // observadores (`Watchers::adopt`). Sale desde el hilo de trabajo.
    void leftRunning(qint64 pid, const QString& command, const QString& why, const QString& folder,
                     const QString& log);

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;
    void performed(const ToolCall& call, ToolResult* result) override;
    QString declined() const override;
    QString activityKind() const override { return QStringLiteral("command"); }
    QString performDetached(const Work& work, bool* failed, int waitMs);

private:
    QString m_command;
    bool m_admin = false;
    // Dónde corre (vacío: la carpeta personal) y si se deja en marcha.
    QString m_folder;
    bool m_background = false;
    QString m_logFolder;
    QString m_log;
    // Lo de la última vez, para su ficha (performed): la salida, el código y
    // cómo acabó si no fue normal (refused, error, stopped, timeout).
    QString m_output;
    int m_exitCode = -1;
    QString m_ended;
    qint64 m_pid = 0;
};

}
