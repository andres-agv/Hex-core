#pragma once

#include <QString>

// Cuándo dos palabras hablan de lo mismo sin ser la misma. Reciben palabras sin
// acentos ni mayúsculas y en singular.
namespace hexcore::memory {

// La misma en otra forma: «canción» y «canciones», «cocinar» y «cocina». No vale
// que empiecen igual: «hermano» no es «hermana», ni «correo», «correr».
bool sameWord(const QString& one, const QString& other);

// La misma conjugada («multa» y «multado», «programando» y «programación»), sin
// mirar de qué tema es: «consumo» no es «consulta».
bool sameRoot(const QString& one, const QString& other);

// De la misma familia («programado», «programando», «programación») o del mismo
// tema («arduino» y «cuda», «chucho» y «perro»). Es una pista más floja.
bool sameFamily(const QString& one, const QString& other);

}
