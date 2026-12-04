#pragma once

#include <QObject>
#include <QString>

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

    Q_INVOKABLE static QString toHtml(const QString& markdown);
};

}
