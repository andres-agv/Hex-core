#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QList>
#include <QString>

// Lo que la memoria le dice al modelo: el bloque de hechos y la nota de
// cierre. Funciones puras. Cómo se juntan con lo demás del mensaje de sistema
// lo decide `hexcore::systemPreamble` (system_prompt.hpp).
namespace hexcore::memory {

struct MemoryBlock {
    QString text;          // vacío si no hay nada que decir
    QList<qint64> used;    // los hechos que entraron, en su orden
};

// Los hechos confirmados que quepan en `maxChars` (solo sus líneas: la
// cabecera y el pie van aparte), siempre enteros (nunca se corta una frase).
// Primero los confirmados más recientemente; `Fact::uses` no cuenta para el
// orden. En tercera persona y atribuidos a la persona: en el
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

}
