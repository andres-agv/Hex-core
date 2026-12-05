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
// - txt: texto plano, sin marcas de Markdown.
// - md: el Markdown tal cual.

// Los formatos que se saben crear, en minúsculas.
QStringList documentFormats();

// El formato tal como lo diga el modelo («PDF», «word», «.docx», «texto»…) en
// uno de `documentFormats`, o vacío si no es ninguno.
QString normalizedDocumentFormat(const QString& format);

// El nombre del fichero: el que propuso el modelo, sin caracteres que no valen
// en un nombre de fichero y con la extensión del formato.
QString documentFileName(const QString& name, const QString& format);

// Lo que lleva el documento, contado sobre el Markdown y en inglés (es para el
// modelo): títulos, tablas, elementos de lista, palabras. No necesita pantalla.
QString describeDocument(const QString& markdown);

// Escribe el documento en `path`. Devuelve vacío si fue bien y, si no, por qué.
// pdf y docx necesitan una QGuiApplication (maquetan texto con fuentes).
QString writeDocument(const QString& format, const QString& title, const QString& markdown, const QString& path);

}
