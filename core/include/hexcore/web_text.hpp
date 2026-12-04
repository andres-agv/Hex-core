#pragma once

#include <QHostAddress>
#include <QList>
#include <QString>
#include <QUrl>

namespace hexcore {

// Un resultado del buscador: lo que este dice de la página, sin haberla abierto.
struct WebResult {
    QString title;
    QString url;
    QString snippet;
};

// Lo que se lee de una página.
struct WebPage {
    QString url;     // la dirección final, tras las redirecciones
    QString title;
    QString text;
    bool pdf = false;
};

// El texto de una página HTML: sin etiquetas, guiones ni estilos, una línea por
// bloque. No ejecuta nada ni carga nada de lo que la página enlace.
WebPage htmlToText(const QString& html);

// Los resultados de la página de DuckDuckGo sin JavaScript, sin los anuncios.
QList<WebResult> parseDuckResults(const QString& html, int limit);

// Una página de control («comprobando tu navegador», captcha…) en vez del
// contenido: texto corto y una de esas frases.
bool looksLikeBotWall(const WebPage& page);

// Por qué esa dirección no se puede leer, o vacío si por su forma vale: solo
// http y https, sin credenciales, en los puertos 80 y 443.
QString webUrlProblem(const QUrl& url);

// La dirección es de Internet: ni este equipo, ni la red de casa, ni rangos
// reservados. Es lo que impide usar la lectura web para alcanzar servicios privados.
bool isPublicAddress(const QHostAddress& address);

}
