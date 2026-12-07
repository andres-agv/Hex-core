#pragma once

// Por dentro de document_writer: lo que lleva un documento, leído del Markdown
// de Qt, y las piezas que comparten las salidas (texto, Word y PDF).

#include <QFont>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTextBlockFormat>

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

QList<Item> readDocument(const QString& markdown);
QString toPlainText(const QList<Item>& items);
QByteArray toDocx(const QList<Item>& items, const QString& title);
QString writePdf(const QString& title, const QString& markdown, const QString& path);

}
