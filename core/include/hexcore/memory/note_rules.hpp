#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QList>
#include <QString>

// Las reglas de las notas que el modelo apunta en la ficha de la persona
// (`remember` y `forget`). Él decide si algo compensa, en qué apartado va y si
// es importante; aquí se comprueba lo que no se le puede fiar: que son palabras
// de la persona y que olvidar lo pidió ella. Funciones puras.
namespace hexcore::memory {

// La frase que se guarda de `quote`, que el modelo copió de `message`. Vacía si
// la persona no escribió eso. Si a la copia le falta el «no» o es una palabra
// suelta, la frase entera; y sin la petición («recuerda que…»). Puede venir sin
// las erratas de la persona (`spelling.hpp`).
QString noteSentence(const QString& quote, const QString& message);

// El apartado que le toca por cómo está dicho; `None` si no se ve claro.
Section guessSection(const QString& sentence);
// El que dijo el modelo, salvo que confunda lo que gusta con lo que no.
Section settledSection(Section given, const QString& sentence);

// Si cuenta algo que tiene entre manos: «estoy desarrollando…», «mi proyecto…».
bool isOngoing(const QString& sentence);
// Si dice dónde vive.
bool isHome(const QString& sentence);
// Si es de lo que el modelo tiene que saber siempre: quién es la persona, su
// salud y cómo quiere que se le conteste. Lo demás (proyectos, familia, gustos,
// dónde vive), aunque sea prioritario, lo ve cuando ella lo menciona: teniéndolo
// delante lo sacaba en un «hola», y prohibírselo no bastaba.
bool alwaysKnown(const Fact& fact);

// Si dos frases dicen lo mismo con las mismas palabras (sin contar las cortas).
bool sameNote(const QString& one, const QString& other);

// Los recuerdos que nombra `text`: el que lo dice igual o, si no hay, los que
// llevan todas sus palabras.
QList<Fact> namedFacts(const QString& text, const QList<Fact>& confirmed);

// Si el mensaje de la persona habla de ese recuerdo (comparten alguna palabra
// con peso), y si además lo deja atrás («olvida…», «ya no…», «no hace falta»).
bool mentions(const QString& message, const Fact& fact);
bool letsGo(const QString& message, const Fact& fact);

}
