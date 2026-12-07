#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QList>
#include <QString>

// Lo que se le dice al modelo al empezar una conversación: el bloque de
// memoria y el mensaje de sistema entero. Funciones puras.
namespace hexcore::memory {

struct MemoryBlock {
    QString text;          // vacío si no hay nada que decir
    QList<qint64> used;    // los hechos que entraron, en su orden
};

// Los hechos confirmados que quepan en `maxChars` (solo sus líneas: la
// cabecera y el pie van aparte), siempre enteros (nunca se corta una frase). Primero los más usados y, a igualdad, los confirmados más
// recientemente. En tercera persona y atribuidos a la persona: en el
// experimento antiguo, los hechos en primera persona hacían que el modelo se
// creyera la persona. Con la orden de no recitarlos y de no decir que ha
// guardado nada (eso lo hace la persona en Configuración). En inglés, como el
// resto de instrucciones; el modelo contesta en el idioma de la persona.
// Solo cuenta lo que llega en estado `Confirmed`.
MemoryBlock memoryBlock(const QList<Fact>& facts, int maxChars);

// La línea fija de cuando la memoria está encendida, al final del sistema:
// que pedir «recuerda…» solo se conteste (en el idioma de la persona) y no
// acabe en un documento. Sin palabras fijas de ningún idioma.
QString rememberNote();

// El tope para los hechos del bloque, en caracteres, para un contexto de `contextTokens`:
// el menor entre 600 tokens y el 3 % del contexto, a 3 caracteres por token.
int memoryBudgetChars(int contextTokens);

// El mensaje de sistema: personalidad, memoria y herramientas, en ese orden y
// separadas por una línea en blanco; las partes vacías no cuentan. Con las dos
// primeras vacías, devuelve `tools` tal cual (el mismo prompt que sin memoria).
QString systemPreamble(const QString& personality, const QString& memory, const QString& tools,
                       const QString& closing = {});

}
