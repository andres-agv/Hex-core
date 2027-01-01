#pragma once

#include "hexcore/confirmed_tool.hpp"
#include "hexcore/web_fetch.hpp"

#include <QStringList>

namespace hexcore {

// Descargar un programa de la web, para el modo agente: `download_file`. Una
// dirección http o https de un archivo (de una versión de GitHub, de la web
// oficial o la que pegue la persona). Antes de bajar nada, la tarjeta enseña
// el archivo, su tamaño, el sitio del que viene (y por dónde redirige), y si es
// de GitHub, el repositorio con sus estrellas, la versión y sus descargas; en
// rojo si no es https. Pregunta siempre. Lo deja en Descargas; si GitHub da su
// huella SHA-256, se comprueba. No ejecuta nada: abrirlo es otro permiso.
class ProgramDownloader : public ConfirmedTool {
    Q_OBJECT
public:
    explicit ProgramDownloader(QObject* parent = nullptr);
    ~ProgramDownloader() override { stopWork(); }

    ToolInfo info() const override;
    QJsonArray declarations() const override;
    QString instructions() const override;
    QStringList rules() const override;
    ToolActivity writing() const override;
    ToolActivity running(const ToolCall& call) const override;
    ToolActivity afterwards() const override;
    QString unavailable() const override;
    bool repeatable(const ToolCall&) const override { return true; }

    // Dónde se guarda: la carpeta de Descargas (o la que digan las pruebas).
    void setFolder(const QString& folder) { m_folder = folder; }
    // Un nombre libre en esa carpeta: «x.exe», o «x (1).exe» si ya está.
    static QString freeName(const QString& folder, const QString& name);
    // Un nombre de archivo que se puede usar tal cual: sin carpetas ni signos
    // que no valen en Windows.
    static QString cleanName(const QString& name);

protected:
    bool prepare(const ToolCall& call, const Work& work, ToolPermission* ask, QString* error) override;
    QString perform(const ToolCall& call, const Work& work, bool* failed) override;
    void performed(const ToolCall& call, ToolResult* result) override;
    QString declined() const override;

private:
    QString m_folder;
    QUrl m_url;
    QString m_name;
    qint64 m_size = -1;
    QString m_expectedSha;
    QString m_repo;
    QString m_savedPath;
    WebSaved m_saved;
};

// Los archivos bajados así en esta sesión: un comando que los ejecuta sale en
// rojo (`CommandRunner::danger`).
void noteDownloaded(const QString& path);
QStringList downloadedFiles();

}
