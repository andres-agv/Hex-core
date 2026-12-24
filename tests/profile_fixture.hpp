#pragma once

#include <QString>
#include <QStringList>

// Una ficha inventada, más larga que lo que cabe delante del modelo.
inline const QStringList& inventedProfile() {
    static const QStringList all = {
        QStringLiteral("Mi perro se llama Byte"),
        QStringLiteral("Mi hermana Lucía vive en Oviedo"),
        QStringLiteral("Mi hermano Pablo es electricista"),
        QStringLiteral("Trabajo en un taller de bicicletas"),
        QStringLiteral("Mi furgoneta es una Renault Trafic de 2014"),
        QStringLiteral("Estoy montando un servidor casero con Debian"),
        QStringLiteral("Me gusta el jazz de los años 50"),
        QStringLiteral("No me gusta el cilantro"),
        QStringLiteral("Suelo correr por las mañanas antes de trabajar"),
        QStringLiteral("Tengo una impresora Brother en el despacho"),
        QStringLiteral("Mi hija empieza el instituto este año"),
        QStringLiteral("Prefiero las respuestas cortas"),
        QStringLiteral("Vivo en Teruel, en un piso sin ascensor"),
        QStringLiteral("Tengo el jardín orientado al norte"),
        QStringLiteral("Estoy aprendiendo a tocar el bajo"),
        QStringLiteral("Me operaron de la rodilla en 2019"),
        QStringLiteral("Mi jefe se llama Ernesto"),
        QStringLiteral("Uso un portátil con una RTX 5070"),
        QStringLiteral("Los jueves juego al ajedrez en el club"),
        QStringLiteral("Mi coche favorito de pequeño era el Mini"),
        QStringLiteral("My favourite board game is Catan"),
        QStringLiteral("No soporto las películas de miedo"),
        QStringLiteral("Hago pan de centeno los domingos"),
        QStringLiteral("Mi madre es celíaca"),
        QStringLiteral("Estoy escribiendo una novela sobre un farero"),
    };
    return all;
}
