#pragma once

// Lo que hay en un fichero de código: sus clases y funciones, línea a línea y sin
// entender el lenguaje. Es para que el modelo sepa qué hay en cada fichero sin leerlo;
// alguna se escapará, y no pasa nada. Solo texto.

#include <QString>
#include <QStringList>

namespace hexcore::detail {

// Los nombres, en el orden en que salen y sin repetir. De «Mesa::leer» detrás de
// «Mesa::abrir», solo «leer».
QStringList outline(const QString& text);
// Las líneas (desde 1) de la función o clase `name`: hasta la siguiente que no esté
// dentro de ella.
bool outlined(const QString& text, const QString& name, int* from, int* to);

}
