#pragma once

#include "hexcore/past_talk.hpp"

#include <QList>
#include <QString>
#include <QStringList>

// Encontrar algo que se dijo en otra conversación (`recall`): con qué palabras
// se busca, qué compensa enseñarle al modelo y cómo. Funciones puras; buscar en
// el disco es de `ConversationStore`.
namespace hexcore::memory {

// Si no dice de qué va: de relleno, o una letra suelta. `folded`: ya sin
// acentos ni mayúsculas.
bool isFillerWord(const QString& folded);
// Si sale en cualquier mensaje y en cualquier recuerdo («gusta», «tengo»).
bool isCommonWord(const QString& folded);

// Con cómo empiezan las palabras que dicen de qué va: «las recetas de pan» da
// «recet» y «pan». Sin las de relleno ni los «ayer» y «qué dijimos». Vacía si
// no queda ninguna.
QStringList recallWords(const QString& query);

// Las palabras que tiene que llevar un mensaje para decir lo mismo que un
// recuerdo: todas, menos las muy cortas y los artículos. Si ninguna dice de qué
// va («me gusta el té»: sin acentos, «te» es cualquier «te»), la frase seguida,
// «gusta el te»; con «gusta» a secas se escondería medio historial.
QStringList statementWords(const QString& sentence);

// Cuántas de `words` empiezan alguna palabra de `text`.
int wordsIn(const QString& text, const QStringList& words);

// Los `most` mejores: los que llevan más palabras y, a igualdad, en el orden en
// que vienen. Fuera los que llevan menos de la mitad que el mejor, y no más de
// dos de la misma conversación.
QList<PastTalk> bestTalks(const QList<PastTalk>& found, const QStringList& words, int most);

// El trozo de `text`, de unos `length` caracteres, donde salen más palabras.
QString passage(const QString& text, const QStringList& words, int length);

// Lo que lee el modelo, sin pasar de `room` caracteres. Vacío si no cabe nada.
QString talksText(const QList<PastTalk>& talks, const QStringList& words, int room);
// Solo de qué se habló y cuándo, detrás de `header`.
QString titlesText(const QString& header, const QList<PastTalk>& talks, int room);

// «2026-12-24» como el principio de ese día aquí. Sin valor si no es una fecha.
QDateTime dayFrom(const QString& text);

}
