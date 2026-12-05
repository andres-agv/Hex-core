#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>

namespace hexui {

// Pasa el Markdown que escribe el modelo al texto con formato que pinta la
// pantalla. Lo hace aquí y no el propio control de texto porque así se puede
// decidir cómo quedan los párrafos y las listas (el control los deja pegados y
// con las listas muy metidas) y se apaga el HTML incrustado: lo que el modelo
// escriba entre ángulos se ve tal cual, no se interpreta.
class Markdown : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // `light`: el tema es claro, y los enlaces y el código llevan sus colores.
    // `link`: el color de los enlaces (el acento elegido); vacío, el de siempre.
    Q_INVOKABLE static QString toHtml(const QString& markdown, bool light = false, const QString& link = {});

    // La respuesta partida en trozos, en orden: texto y bloques de código. Cada
    // trozo es un mapa con `code` (si es código) y `html` (lo que se pinta); los
    // de código llevan además `text` (el código tal cual, para copiarlo o
    // guardarlo) y `language` (el que puso el modelo tras las comillas, o
    // vacío) y `columns` (las letras de su línea más larga). Un bloque que aún no se ha cerrado (la respuesta sigue saliendo)
    // ya es código.
    Q_INVOKABLE static QVariantList pieces(const QString& markdown, bool light = false, const QString& link = {});

    // El código con sus colores, listo para pintar.
    Q_INVOKABLE static QString highlight(const QString& code, const QString& language, bool light = false);

    // La extensión de fichero que va con ese lenguaje («py», «cpp»…), o «txt».
    Q_INVOKABLE static QString suffix(const QString& language);

    Q_INVOKABLE static void copy(const QString& text);

    // Guarda el texto en ese fichero. Devuelve vacío si fue bien y, si no, por qué.
    Q_INVOKABLE static QString saveText(const QUrl& file, const QString& text);
};

}
