#pragma once

// Por dentro de document_writer: lo que lleva un documento, leído del Markdown
// de Qt, y las piezas que comparten las salidas (Word y PDF). El texto plano sale
// de las líneas del Markdown, sin pasar por Qt (document_text).

#include <QFont>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTextBlockFormat>

class QTextDocument;

namespace hexcore::detail {

// ---- Lo que lleva el documento, leído del Markdown de Qt ----

struct Run {
    QString text;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool code = false;
    QString link;
};

struct Para {
    enum Kind { Normal, Heading, ListItem, Code, Quote, Rule };
    Kind kind = Normal;
    int level = 0;          // de título (1-6) o de lista (0 la de fuera)
    bool ordered = false;
    int number = 0;         // el de su elemento, en una lista numerada
    int list = -1;          // qué lista es, para numerar cada una desde su principio
    int listStart = 1;
    int check = 0;          // casilla: 0 ninguna, 1 sin marcar, 2 marcada
    Qt::Alignment align = Qt::AlignLeft;   // la de su columna, en una tabla
    QList<Run> runs;

    QString plain() const {
        QString text;
        for (const Run& run : runs)
            text += run.text;
        return text;
    }
};

struct Table {
    QList<QList<QList<Para>>> rows;   // filas, celdas, párrafos de cada celda
};

struct Item {
    bool table = false;
    Para para;
    Table grid;
};

QFont documentFont(qreal points);
QStringList monospaceFamilies();
bool isCodeBlock(const QTextBlockFormat& format);

// Una tabla en las líneas del Markdown.
struct SourceTable {
    qsizetype first = 0;              // la cabecera
    qsizetype last = 0;               // su última línea
    QString prefix;                   // la sangría o la cita que lleva delante
    QList<QStringList> rows;          // sin la línea de rayas
    QList<Qt::AlignmentFlag> columns;
};
QList<SourceTable> findTables(const QStringList& lines);

// Lee el Markdown en `document` conservando los saltos de línea de cada párrafo.
void loadMarkdown(QTextDocument* document, const QString& markdown);
QList<Item> readDocument(const QString& markdown);
// Sin marcas de Markdown, línea a línea: los saltos y los espacios, como estaban.
QString plainText(const QString& markdown);
// Lo mismo con un trozo de una línea (una celda, un título).
QString withoutMarks(const QString& text);
QByteArray toDocx(const QList<Item>& items, const QString& title);
// Un Excel con una hoja por tabla; vacío si no hay ninguna.
QByteArray toXlsx(const QString& markdown, const QString& title);
// Cómo se llamarán sus hojas.
QStringList sheetNames(const QString& markdown, const QString& title);
// Lo que está mal en sus fórmulas, para el modelo; vacío si nada.
QString formulaProblems(const QString& markdown, const QString& title);
QString writePdf(const QString& title, const QString& markdown, const QString& path);

}
