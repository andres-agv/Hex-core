#pragma once

#include <QString>
#include <QStringList>

// Las erratas de los recuerdos. El modelo propone la frase bien escrita y aquí
// se comprueba que solo cambian unas letras («37 alños» → «37 años»): los
// números, los nombres propios, el «no» y el género no se tocan. Ante la duda,
// que no: siempre queda la frase de la persona. Funciones puras.
namespace hexcore::memory {

// Si `fixed` es `written` sin erratas (o la misma, con otros acentos). `told`:
// lo que acaba de decir la persona al pedir la corrección; las palabras que
// salen ahí valen aunque cambien un nombre o un número («es Bite, no Byte»).
bool respells(const QString& fixed, const QString& written, const QString& told = {});

// El trozo de alguna de estas frases que el modelo quiso copiar en `quote`.
struct SpelledPiece {
    int sentence = -1;     // cuál; -1 si ninguna
    QString theirs;        // como lo escribió la persona
    bool onlyTypos = false;  // `quote` es eso sin erratas; si no, cambia algo más
};
SpelledPiece spelledPiece(const QStringList& sentences, const QString& quote);

// Si la persona pide corregir algo o señala que está mal escrito.
bool asksToCorrect(const QString& message);

}
