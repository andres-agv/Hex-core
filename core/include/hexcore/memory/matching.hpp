#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QList>
#include <QString>

// Qué recuerdos vienen al caso de un mensaje, para dárselos al modelo sin que
// los busque: delante solo tiene quién es la persona. Funciones puras.
namespace hexcore::memory {

// Los `most` que mejor encajan: primero los prioritarios (`Fact::priority`), y
// siempre el que mejor encaja de todos. Encaja el que comparte con el
// mensaje dos palabras de las que dicen de qué va, o una si la persona habla de
// ella como suya («mi perro»), si es un nombre propio del recuerdo («Lucía») o
// si el recuerdo es importante o prioritario («soy alérgico al marisco»). Y si la persona está
// contando algo suyo, basta con el tema: «hoy he programado una app» trae «estoy
// desarrollando un motor en CUDA».
QList<Fact> clearMatches(const QString& message, const QList<Fact>& facts, int most);

// Si pregunta por todo lo que se sabe de ella («¿qué sabes de mí?»).
bool asksWhatIsKnown(const QString& message);

}
