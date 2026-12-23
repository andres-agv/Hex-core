#pragma once

#include "hexcore/memory/memory_types.hpp"

#include <QList>
#include <QString>
#include <QStringList>

// Lo que la persona le pide a la memoria con sus palabras y que se atiende sin
// el modelo: guardar su frase tal cual cuando el extractor no saca nada, y
// olvidar. Funciones puras.
namespace hexcore::memory {

// La frase que pidió recordar, tal cual y sin la petición: de «Oye, recuerda
// que no me gusta el cilantro» sale «no me gusta el cilantro»; de «Soy celíaco,
// apúntalo», «Soy celíaco». Vacía si no hay una petición clara: una pregunta,
// «eso me recuerda a…» o «recuerda la lista de antes». Nunca pasa de
// `kMaxSentence`.
QString literalRequest(const QString& message);

// Si lo pide con palabras que también se dicen de la tarea («ten en cuenta…»,
// «guárdalo», «keep in mind…»): solo cuentan cuando hablan de la persona. «Ten
// en cuenta que soy celíaco» sí; «ten en cuenta que el texto es para niños», no.
bool asksInPassing(const QString& message);

// Lo que pide olvidar, por palabras.
struct ForgetRequest {
    bool asked = false;
    // Habla de lo guardado («mi perro», «que soy…», «de tu memoria») y no de
    // la conversación («olvida lo de Python, hazlo en C»).
    bool sure = false;
    bool all = false;         // «todo lo de mi perro»
    bool everything = false;  // «olvida todo lo que sabes de mí»
    QStringList words;        // las que señalan qué, normalizadas
};
ForgetRequest forgetRequest(const QString& message);

// Qué hacer con esa petición. Olvidar no tiene vuelta atrás: solo se borra lo
// que lleva todas las palabras y no deja duda; si no, se ofrece en `close`
// para que la persona diga cuál.
struct ForgetMatch {
    QList<Fact> erase;
    QList<Fact> close;
};
ForgetMatch matchForget(const ForgetRequest& request, const QList<Fact>& confirmed);

}
