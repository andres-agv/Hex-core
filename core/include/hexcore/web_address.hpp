#pragma once

#include <QString>
#include <QUrl>

namespace hexcore {

// Direcciones web para el panel lateral y para la herramienta que las abre:
// quién es de casa y qué quiere decir lo que se escribe en la barra.

// La dirección lleva a este equipo o a la red de casa, por su nombre
// («localhost», «nas.local», «router») o por su número. A qué número lleva un
// nombre de fuera no se mira.
bool isHomeAddress(const QUrl& url);

// Es http o https, con nombre de sitio.
bool isWebPage(const QUrl& url);

// Lo que se escribe en la barra del navegador: una dirección, con o sin
// «https://», o unas palabras, que se buscan. Nunca da otra cosa que http o
// https; vacío da una dirección vacía.
QUrl addressFromText(const QString& text);

}
