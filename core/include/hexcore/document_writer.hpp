#pragma once

#include <QString>
#include <QStringList>

namespace hexcore {

// Los documentos que el modelo crea en el chat (`create_document`): escribe el
// contenido en Markdown y aquí se convierte al formato pedido.
//
// - pdf: el Markdown maquetado en A4, con títulos, listas, tablas y código.
// - docx: un documento de Word de verdad (párrafos con estilo, listas
//   numeradas, tablas, enlaces), escrito a mano: es XML dentro de un zip.
// - xlsx: un Excel con una hoja por cada tabla del Markdown; los números, fechas,
//   porcentajes, dinero y fórmulas («=SUM(B2:B9)») son de verdad.
// - txt: texto plano, sin marcas de Markdown: sus saltos de línea y sus espacios
//   como estaban, y las tablas alineadas en columnas.
// - md: el Markdown tal cual.
//
// - code: un fichero de texto con su propia extensión (main.cpp, datos.csv,
//   Makefile): su texto tal cual, sin leerlo como Markdown.
//
// `writeDocument` escribe además los ZIP de `create_zip`: con el formato «zip»,
// el contenido es la lista de lo que lleva, en JSON, y no Markdown.

// Los que se hacen con Markdown, en minúsculas.
QStringList documentFormats();

// El formato tal como lo diga el modelo («PDF», «word», «.docx», «texto»…) en
// uno de `documentFormats`, o vacío si no es ninguno.
QString normalizedDocumentFormat(const QString& format);
// Los que no son el texto que escribió el modelo: un PDF, un Word o un Excel.
bool isLaidOut(const QString& format);

// El nombre del fichero: el que propuso el modelo, sin caracteres que no valen
// en un nombre de fichero y con la extensión del formato.
QString documentFileName(const QString& name, const QString& format);

// El nombre de un fichero que va tal cual (formato «code»), con su extensión: la
// que lleva `name` o la del lenguaje que diga `format` («cpp», «python»). Vacío
// si no es uno de esos: se pidió un PDF o un Word, o es texto corriente.
QString codeFileName(const QString& name, const QString& format);
// El texto de uno de esos, sin la valla de código que algún modelo le pone
// alrededor (```cpp … ```).
QString codeText(const QString& content);

// Lo que lleva el documento, contado sobre el Markdown y en inglés (es para el
// modelo): títulos, tablas, elementos de lista, palabras. No necesita pantalla.
QString describeDocument(const QString& markdown);
// Lo mismo de un Excel: sus hojas. Vacío si no hay ninguna tabla que poner.
QString describeWorkbook(const QString& markdown, const QString& title);
// Las fórmulas que no van a dar un resultado, una por línea y con lo que hay en
// cada fila y columna, para que el modelo las corrija. Vacío si están bien.
QString workbookMistakes(const QString& markdown, const QString& title);

// Escribe el documento en `path`. Devuelve vacío si fue bien y, si no, por qué.
// pdf, docx y xlsx necesitan una QGuiApplication (maquetan texto con fuentes).
QString writeDocument(const QString& format, const QString& title, const QString& markdown, const QString& path);

}
