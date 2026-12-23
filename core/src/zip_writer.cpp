#include "zip_writer.hpp"

#include <QFile>
#include <QFileInfo>

#include <array>

namespace hexcore::detail {

namespace {

// Hasta aquí un fichero se lee entero y se comprime de una vez. Uno mayor (un
// vídeo, una imagen de disco) va a trozos y sin comprimir.
const qint64 kWhole = 128LL * 1024 * 1024;
const qint64 kChunk = 1024 * 1024;

void put16(QByteArray& out, quint16 v) {
    out.append(char(v & 0xff));
    out.append(char(v >> 8));
}

void put32(QByteArray& out, quint32 v) {
    put16(out, quint16(v & 0xffff));
    put16(out, quint16(v >> 16));
}

quint32 crc32(const QByteArray& data, quint32 crc = 0) {
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> made{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            made[i] = c;
        }
        return made;
    }();
    crc = ~crc;
    for (const char byte : data)
        crc = table[(crc ^ quint8(byte)) & 0xff] ^ (crc >> 8);
    return ~crc;
}

// Comprimido como lo quiere un ZIP: lo de `qCompress` sin el tamaño que pone
// delante (4 bytes), la cabecera de zlib (2) y su suma del final (4).
QByteArray deflated(const QByteArray& data) {
    const QByteArray packed = qCompress(data);
    return packed.size() > 10 ? packed.mid(6, packed.size() - 10) : QByteArray();
}

// La fecha como la guarda un ZIP, que empieza en 1980.
void putTime(QByteArray& out, const QDateTime& when) {
    const QDateTime local = when.isValid() ? when.toLocalTime() : QDateTime::currentDateTime();
    const QDate date = local.date();
    const QTime time = local.time();
    put16(out, quint16((time.hour() << 11) | (time.minute() << 5) | (time.second() / 2)));
    put16(out, quint16(((qBound(1980, date.year(), 2107) - 1980) << 9) | (date.month() << 5) | date.day()));
}

}

// Lo que va igual delante del fichero y en el índice.
QByteArray ZipWriter::header(const Entry& entry) {
    QByteArray out;
    put16(out, 20);       // versión necesaria
    put16(out, 0x0800);   // nombres en UTF-8
    put16(out, entry.method);
    putTime(out, entry.when);
    put32(out, entry.crc);
    put32(out, quint32(entry.packed));
    put32(out, quint32(entry.size));
    put16(out, quint16(entry.name.size()));
    put16(out, 0);
    return out;
}

bool ZipWriter::write(const QByteArray& bytes) {
    if (m_out->write(bytes) == bytes.size())
        return true;
    m_broken = true;
    m_error = m_out->errorString();
    return false;
}

bool ZipWriter::begin(Entry* entry, const QString& name, qint64 bytes) {
    entry->name = name.toUtf8();
    entry->offset = m_out->pos();
    if (m_broken)
        return false;
    if (entry->name.isEmpty() || entry->name.size() > 0xffff) {
        m_error = QStringLiteral("the name is not valid");
        return false;
    }
    if (m_entries >= kMaxFiles || entry->offset + m_central.size() + bytes > kMaxBytes) {
        m_broken = true;
        m_error = QStringLiteral("a ZIP cannot be larger than about 4 GB or have more than %1 files").arg(kMaxFiles);
        return false;
    }
    return true;
}

// Lo escrito de este no vale: el siguiente va encima.
bool ZipWriter::undo(const Entry& entry, const QString& why) {
    m_error = why;
    m_broken = m_broken || !m_out->seek(entry.offset);
    return false;
}

void ZipWriter::index(const Entry& entry) {
    put32(m_central, 0x02014b50);
    put16(m_central, 0x0314);   // hecho como en Unix, para los permisos
    m_central += header(entry);
    put16(m_central, 0);        // comentario
    put16(m_central, 0);        // disco
    put16(m_central, 0);
    put32(m_central, quint32(entry.runnable ? 0100755 : 0100644) << 16);
    put32(m_central, quint32(entry.offset));
    m_central += entry.name;
    ++m_entries;
}

bool ZipWriter::add(const QString& name, const QByteArray& data, const QDateTime& when, bool runnable) {
    Entry entry;
    entry.when = when;
    entry.runnable = runnable;
    const QByteArray packed = m_compress ? deflated(data) : QByteArray();
    const bool smaller = !packed.isEmpty() && packed.size() < data.size();
    const QByteArray& bytes = smaller ? packed : data;
    entry.method = smaller ? 8 : 0;
    entry.crc = crc32(data);
    entry.size = data.size();
    entry.packed = bytes.size();
    if (!begin(&entry, name, bytes.size()))
        return false;
    QByteArray local;
    put32(local, 0x04034b50);
    local += header(entry) + entry.name;
    if (!write(local) || !write(bytes))
        return undo(entry, m_error);
    index(entry);
    return true;
}

bool ZipWriter::addFile(const QString& name, const QString& path, const std::function<bool()>& stopped) {
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        m_error = in.errorString();
        return false;
    }
    const QFileInfo info(path);
    if (in.size() <= kWhole) {
        const QByteArray data = in.readAll();
        if (in.error() != QFileDevice::NoError) {
            m_error = in.errorString();
            return false;
        }
        return add(name, data, info.lastModified(), info.isExecutable());
    }
    Entry entry;
    entry.when = info.lastModified();
    entry.runnable = info.isExecutable();
    if (!begin(&entry, name, in.size()))
        return false;
    // La cabecera lleva la suma y el tamaño, que se saben al acabar: se deja el
    // hueco y se vuelve a por él.
    QByteArray local;
    put32(local, 0x04034b50);
    if (!write(local + header(entry) + entry.name))
        return undo(entry, m_error);
    while (!in.atEnd()) {
        if (stopped && stopped())
            return undo(entry, QStringLiteral("stopped"));
        const QByteArray chunk = in.read(kChunk);
        if (chunk.isEmpty())
            break;
        entry.crc = crc32(chunk, entry.crc);
        entry.size += chunk.size();
        // Puede crecer mientras se lee.
        if (entry.offset + entry.size > kMaxBytes)
            return undo(entry, QStringLiteral("it is too large for a ZIP"));
        if (!write(chunk))
            return undo(entry, m_error);
    }
    if (in.error() != QFileDevice::NoError)
        return undo(entry, in.errorString());
    entry.packed = entry.size;
    const qint64 end = m_out->pos();
    if (!m_out->seek(entry.offset) || !write(local + header(entry)) || !m_out->seek(end)) {
        m_broken = true;
        return undo(entry, m_out->errorString());
    }
    index(entry);
    return true;
}

bool ZipWriter::finish() {
    if (m_broken)
        return false;
    const qint64 start = m_out->pos();
    QByteArray end;
    put32(end, 0x06054b50);
    put16(end, 0);
    put16(end, 0);
    put16(end, quint16(m_entries));
    put16(end, quint16(m_entries));
    put32(end, quint32(m_central.size()));
    put32(end, quint32(start));
    put16(end, 0);
    if (!write(m_central) || !write(end))
        return false;
    // Si se deshizo uno, puede quedar algo suyo detrás.
    if (auto* file = qobject_cast<QFileDevice*>(m_out); file && !file->resize(file->pos())) {
        m_error = file->errorString();
        return false;
    }
    return true;
}

}
