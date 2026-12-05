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

// Un enlace de una página a un archivo (un PDF, un ZIP, una imagen…).
struct WebFileLink {
    QString name;    // el nombre del archivo, sacado de la dirección
    QString url;
};

// Lo que se lee de una página.
struct WebPage {
    QString url;     // la dirección final, tras las redirecciones
    QString title;
    QString text;
    bool pdf = false;
    QList<WebFileLink> files;   // los archivos que enlaza, si es HTML
};

// Un archivo de la web visto sin bajarlo entero: lo que dice el servidor.
struct WebFile {
    QString url;     // la dirección final, tras las redirecciones
    QString name;
    qint64 size = -1;   // -1 si el servidor no lo dice
    QString type;       // el tipo MIME, sin parámetros
};

// Los enlaces de la página a archivos que se descargan (por la extensión de la
// dirección: documentos, comprimidos, imágenes, audio, vídeo, instaladores),
// resueltos contra `base`, sin repetir y como mucho `limit`.
QList<WebFileLink> fileLinks(const QString& html, const QUrl& base, int limit);

// El texto de una página HTML: sin etiquetas, guiones ni estilos, una línea por
// bloque y una fila de tabla por línea, con las celdas separadas por « | »;
// el código de un `pre`, con sus líneas y su sangría.
// Quita lo que no es contenido: menús, cabeceras y pies del sitio, barras
// laterales, formularios, avisos de cookies, lo oculto y las líneas cortas que
// son casi todo enlace, salvo los titulares; si la página marca su contenido (`main`, `article`),
// se queda con eso. Si limpiándola no queda casi nada, la da entera. No
// ejecuta nada ni carga nada de lo que la página enlace.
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
