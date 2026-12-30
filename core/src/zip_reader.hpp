#pragma once

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// Leer un ZIP de fuera y descomprimirlo. Lo que trae no es de fiar: los nombres
// se limpian (nada sale de su carpeta), no se crean enlaces, y de cada fichero no
// se escribe más de lo que dice que ocupa. Interno.
namespace hexcore::detail {

// Un nombre que vale dentro de un ZIP o al sacarlo, con sus carpetas: ni rutas
// de un disco, ni «..», ni letras o nombres que Windows no admite. Vacío si no
// queda nada.
QString zipEntryName(QString given);

class ZipReader {
public:
    struct Entry {
        QString name;        // limpio, con «/»
        quint16 method = 0;
        quint32 crc = 0;
        qint64 packed = 0;
        qint64 size = 0;
        qint64 offset = 0;
        bool runnable = false;
    };

    // Lee el índice. False si no es un ZIP que se sepa abrir; `error` dice por qué,
    // en inglés.
    bool open(const QString& path);
    // Solo los ficheros: las carpetas salen de sus nombres.
    const QList<Entry>& entries() const { return m_entries; }
    // Los que no se sacan: enlaces y nombres que no valen.
    int left() const { return m_left; }
    qint64 total() const;
    QString error() const { return m_error; }

    // Saca uno a `path`, que no existe. False si no se pudo o viene dañado.
    bool extract(const Entry& entry, const QString& path, const std::function<bool()>& stopped = {});
    // Uno en memoria; vacío si ocupa más de `most` o viene dañado.
    QByteArray read(const Entry& entry, qint64 most);

private:
    bool fail(const QString& why);
    bool copy(const Entry& entry, QIODevice* out, const std::function<bool()>& stopped);

    QFile m_file;
    QList<Entry> m_entries;
    int m_left = 0;
    QString m_error;
};

// Lo que lleva, para el modelo: dónde está, y cada fichero con su tamaño. Vacío,
// con el porqué, si no se puede abrir.
QString describeZip(const QString& path, QString* error);
// De una lista de esas, el ZIP del que salió, si sigue siendo el mismo.
QString zipOfDescription(const QString& text);

struct Unpacked {
    QString folder;       // la que se creó
    QStringList files;    // dentro de ella, primero lo de fuera
    qint64 bytes = 0;
    int left = 0;
    QString error;        // en inglés; con él, no queda nada
};

// Lo descomprime en una carpeta nueva dentro de `parent`, con el nombre del ZIP
// (o el de la única carpeta que lleva dentro). Nunca escribe en una que ya
// exista. `stopped` se mira a menudo: parado o con un fallo, se deshace todo.
// `progress`: cuántos van y de cuántos.
Unpacked unpackZip(const QString& zip, const QString& parent, const std::function<bool()>& stopped = {},
                   const std::function<void(int, int)>& progress = {});

}
