#pragma once

#include <QList>
#include <QString>

namespace hexcore::detail {

// El texto para buscar en él: sin acentos ni mayúsculas. `origin`, si se pide:
// para cada carácter del resultado, de qué posición del texto sale.
QString fold(const QString& text, QList<qsizetype>* origin = nullptr);

}
