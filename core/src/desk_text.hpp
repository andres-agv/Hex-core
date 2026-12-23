#pragma once

// Lo que la mesa de trabajo hace con el texto de un fichero: encontrar el trozo
// que el modelo quiere cambiar, sacar los títulos, leer por líneas o por
// secciones. Sin disco ni modelo: solo texto, con los saltos de línea como «\n».

#include <QList>
#include <QString>
#include <QStringList>

namespace hexcore::detail {

// Un trozo del texto: dónde empieza y cuánto mide.
struct Span {
    qsizetype at = 0;
    qsizetype size = 0;
};

// Dónde está `piece` en `text`, todas las veces que esté. Primero tal cual; si
// no aparece, aceptando otros espacios y saltos de línea entre las palabras y
// comillas o rayas de otra forma (el modelo escribe «"» donde el texto tiene
// «“», o une dos líneas). Vacío si no está o si `piece` está en blanco.
QList<Span> locate(const QString& text, const QString& piece);
// La línea (desde 1) en la que cae esa posición.
int lineOf(const QString& text, qsizetype at);
int lineCount(const QString& text);
// Las palabras: lo que lleva alguna letra o cifra entre espacios.
int wordCount(const QString& text);
// Los títulos: en Markdown, las líneas «#»; en texto llano, las que empiezan
// por «Capítulo», «Chapter», «Parte» o «Part». Tal cual, sin espacios alrededor.
QStringList headings(const QString& text);
// Las líneas de `from` a `to` (desde 1, las dos incluidas) con su número
// delante, sin pasar de `maxChars`. En `last`, la última que entró.
QString numbered(const QString& text, int from, int to, int maxChars, int* last);
// Las líneas de la sección cuyo título contiene `title` (sin mirar mayúsculas
// ni acentos): del título hasta antes del siguiente de su nivel o más alto.
bool section(const QString& text, const QString& title, int* from, int* to);
// Hasta `count` líneas que más palabras comparten con `piece`, con su número:
// para que el modelo vea qué hay de verdad donde creía que estaba su trozo.
QStringList nearest(const QString& text, const QString& piece, int count);
// Un párrafo que está dos veces, con casi las mismas palabras: cómo empieza y
// cuántas palabras tiene.
struct Repeated {
    QString start;
    int words = 0;
};
// Los párrafos largos (de 25 palabras o más) de `text` que repiten uno de antes.
// No mira los bloques de código, que se parecen entre sí.
QList<Repeated> repeatedParagraphs(const QString& text);
// Los que `after` repite y `before` no, si entre todos son un pasaje (50
// palabras) y no una frase que vuelve a propósito. Vacío: el cambio no repite nada.
QList<Repeated> newlyRepeated(const QString& before, const QString& after);
// Las líneas que contienen `wanted` (sin mirar mayúsculas ni acentos), con su
// número, sin pasar de `maxChars`.
QStringList matching(const QString& text, const QString& wanted, int maxChars);

}
