#pragma once

#include <QString>

namespace hexcore {

// El mensaje de sistema de la conversación: personalidad, memoria,
// instrucciones de las herramientas y la nota de cierre (de la memoria), en ese
// orden y separadas por una línea en blanco; las partes vacías no cuentan. Con
// todo vacío salvo `tools`, devuelve `tools` tal cual: el mismo prompt que sin
// personalidad ni memoria. Cada parte la escribe quien la conoce; aquí solo se
// juntan, para que `ChatSession` no dependa del módulo de memoria.
QString systemPreamble(const QString& personality, const QString& memory, const QString& tools,
                       const QString& closing = {});

}
