#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

namespace hexcore {

// Lo que el panel lateral de la ventana necesita saber de un fichero del
// equipo para enseñarlo: de qué clase es y, si es texto, lo que pone. Solo
// lee, y solo para la persona: nada de esto llega al modelo.
class FilePreview : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // Lo más que se enseña de un fichero de texto.
    static constexpr qint64 kMaxText = 400 * 1024;

    // Cómo se enseña: "pdf", "image", "html", "markdown", "code" (texto con
    // colores, ver `language`), "text" o "none" (no se sabe enseñar aquí: un
    // programa, un Word, un ZIP, o no existe).
    Q_INVOKABLE static QString kind(const QString& path);
    // El lenguaje de un fichero de código, como lo entiende el resaltado
    // («cpp», «python»…); vacío si no es código.
    Q_INVOKABLE static QString language(const QString& path);
    // La extensión de un lenguaje, como lo nombra un bloque de código o el
    // modelo («python», «c++»); "txt" si no se conoce.
    static QString suffixFor(const QString& language);
    // Si un fichero con ese nombre es de texto (código, datos, configuración…),
    // exista o no: los que el modelo puede escribir tal cual.
    static bool isText(const QString& name);
    // Si abrirlo con el equipo lo ejecutaría (un programa, un .bat): de esos se
    // abre la carpeta.
    Q_INVOKABLE static bool runnable(const QString& path);
    // El texto de un fichero: `text`, `truncated` (no cabía entero) y `error`
    // (en inglés, vacío si fue bien).
    Q_INVOKABLE static QVariantMap text(const QString& path);
    // El nombre para la pestaña.
    Q_INVOKABLE static QString title(const QString& path);
};

}
