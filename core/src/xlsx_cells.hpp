#pragma once

#include <QString>

// Las celdas de un Excel por su nombre, para leerlo y para escribirlo. Interno.
namespace hexcore::detail {

// «BC12» → 54, contando desde 0; -1 si no es una columna.
int columnOf(const QString& cell);
// 54 → «BC».
QString columnName(int column);

}
