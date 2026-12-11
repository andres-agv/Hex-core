#pragma once

#include <QString>

namespace hexcore {

// El texto que genera un modelo que piensa trae el razonamiento mezclado con la
// respuesta, entre dos marcas que el motor anuncia (p. ej. «<think>» y
// «</think>»). Esto lo parte en las dos cosas.
struct ThinkingSplit {
    QString thinking;
    QString answer;
    // El texto acaba dentro del pensamiento: la marca de cierre no ha llegado.
    bool open = false;
    // La respuesta acabó en una marca de cierre suelta: lo que venga detrás no
    // cuenta, así que no hace falta seguir generando.
    bool ended = false;
};

// `startsOpen`: el prompt ya dejó el pensamiento abierto, así que el texto
// empieza dentro de él. `final` false: el texto sigue llegando, y si acaba con
// el principio de una marca ese trozo se retiene hasta saber si lo es.
// Sin marca de cierre no hay nada que partir: todo es respuesta.
ThinkingSplit splitThinking(const QString& raw, const QString& openMark, const QString& closeMark,
                            bool startsOpen, bool final);

// Si el prompt acaba abriendo el razonamiento: la marca de apertura cerca del
// final (puede llevar una etiqueta detrás, «<|channel>thought») y sin cierre.
// Entonces lo que se genere empieza dentro de él.
bool promptOpensThinking(const QString& prompt, const QString& openMark, const QString& closeMark);

}
