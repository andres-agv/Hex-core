#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QList>
#include <QString>
#include <QStringList>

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
// Primero los prioritarios, luego los importantes y, en cada grupo, los confirmados más recientemente; los que entran van juntos por apartado (quién es, hábitos, lo
// que le gusta y lo que no), como la ficha que se ve en Configuración;
// `Fact::uses` no cuenta para el orden. Lo guardado tal cual lleva su fecha: puede
// decir «mañana». En tercera persona y atribuidos a la persona: en el
// experimento antiguo, los hechos en primera persona hacían que el modelo se
// creyera la persona. Sin órdenes de callárselos: aquí solo llega quién es
// (`alwaysKnown`). En inglés, como el
// resto de instrucciones; el modelo contesta en el idioma de la persona.
// Solo cuenta lo que llega en estado `Confirmed`.
MemoryBlock memoryBlock(const QList<Fact>& facts, int maxChars);

// La línea fija de cuando la memoria está encendida, al final del sistema:
// que pedir «recuerda…» solo se conteste (en el idioma de la persona) y no
// acabe en un documento. Sin palabras fijas de ningún idioma. Con `notes`, el
// modelo lleva la ficha él (`remember` y `forget`), y eso es lo que se le dice.
QString rememberNote(bool notes = false);

// Los recuerdos que Hex pone junto a un mensaje porque vienen al caso
// (`clearMatches`). Vacío sin ninguno.
QString matchingNote(const QList<Fact>& facts);

// Lo que se le dice al modelo, junto al mensaje, cuando la persona pide olvidar:
// lo que ya se borró, entre qué dudó Hex (no se borró nada) o que todo de una
// vez se hace en Configuración. Con las palabras de los recuerdos.
QString forgottenNote(const QStringList& gone);
QString forgetWhichNote(const QStringList& close);
QString forgetAllNote();

// El tope para los hechos del bloque, en caracteres, para un contexto de `contextTokens`:
// el menor entre 600 tokens y el 3 % del contexto, a 3 caracteres por token.
int memoryBudgetChars(int contextTokens);

}
