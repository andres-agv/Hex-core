#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QFileDevice>
#include <QString>

#include <functional>

// Escribir un ZIP: lo que es un .docx por dentro, lo que empaqueta el modelo en
// el chat y lo que empaqueta el agente. El formato de siempre, sin ZIP64: ni
// 4 GB ni 65535 ficheros. Interno.
namespace hexcore::detail {

class ZipWriter {
public:
    // Lo más que ocupa y los que caben, con margen para el índice.
    static constexpr qint64 kMaxBytes = 0xF0000000LL;
    static constexpr int kMaxFiles = 65000;

    // `out`, abierto para escribir y que se pueda recorrer (un fichero, un
    // QBuffer). `compress` false: los guarda tal cual, como quiere un .docx.
    explicit ZipWriter(QIODevice* out, bool compress = true) : m_out(out), m_compress(compress) {}

    // Un fichero, con sus carpetas en el nombre («css/estilo.css»). False si no
    // entró; lo que ya había sigue bien y `error` dice por qué.
    bool add(const QString& name, const QByteArray& data, const QDateTime& when = QDateTime::currentDateTime(),
             bool runnable = false);
    // Uno del disco. Si `stopped` dice que sí, se deja a medias y no entra.
    bool addFile(const QString& name, const QString& path, const std::function<bool()>& stopped = {});
    // Escribe el índice. Sin él no es un ZIP.
    bool finish();

    int count() const { return m_entries; }
    QString error() const { return m_error; }
    // El fallo es del sitio donde se escribe (el disco lleno) o ya no cabe más:
    // seguir con el siguiente no arregla nada.
    bool broken() const { return m_broken; }

private:
    struct Entry {
        QByteArray name;
        QDateTime when;
        bool runnable = false;
        quint16 method = 0;
        quint32 crc = 0;
        qint64 packed = 0;
        qint64 size = 0;
        qint64 offset = 0;
    };
    bool begin(Entry* entry, const QString& name, qint64 bytes);
    bool write(const QByteArray& bytes);
    bool undo(const Entry& entry, const QString& why);
    void index(const Entry& entry);
    static QByteArray header(const Entry& entry);

    QIODevice* m_out;
    bool m_compress;
    bool m_broken = false;
    int m_entries = 0;
    QByteArray m_central;
    QString m_error;
};

}
