#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace hexcore::detail {

// Buscar por palabras cuando el texto tal cual no está: «búsquedas web por mensaje» no
// sale en ninguna línea, pero «Las búsquedas tienen su tope (`kMaxSearches` en `WebTools`,
// 3 por mensaje» sí lleva las tres. Sin mayúsculas ni acentos, en cualquier orden, y con
// los nombres de código por partes (`kMaxSearches`: max, searches).
class WordSearch {
public:
    explicit WordSearch(const QString& needle);

    void look(const QString& file, const QString& text);
    // Las líneas que más palabras llevan (pesan más las que salen en menos ficheros), por
    // ficheros y con su número; vacío si nada se parece.
    QString report() const;

    static QStringList wordsOf(const QString& needle);

private:
    struct Line {
        int file = 0;
        int number = 0;
        quint32 words = 0;
        QString text;
    };
    QStringList m_words;
    QStringList m_files;
    QList<Line> m_lines;
    QList<int> m_seen;   // por palabra, en cuántos ficheros sale
    int m_looked = 0;
};

}
