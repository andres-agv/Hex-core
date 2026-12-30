#include "zip_reader.hpp"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QtEndian>

#include <algorithm>

#include <zlib.h>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

#include "disk_walk.hpp"

namespace hexcore::detail {

namespace {

// Lo más que se descomprime. Un proyecto no llega; una bomba, sí.
const qint64 kMaxBytes = 2LL * 1024 * 1024 * 1024;
const int kMaxFiles = 20000;
// Los que se nombran en la lista del modelo.
const int kListed = 200;
const qint64 kChunk = 256 * 1024;

const QLatin1String kHeading("ZIP file: ");

quint16 u16(const QByteArray& b, qsizetype at) {
    return qFromLittleEndian<quint16>(b.constData() + at);
}
quint32 u32(const QByteArray& b, qsizetype at) {
    return qFromLittleEndian<quint32>(b.constData() + at);
}

// Los nombres van en UTF-8 si lo dice la marca; si no, en lo que usara quien lo
// hizo: UTF-8 si lo parece o la página de códigos de la consola.
QString nameFrom(const QByteArray& bytes, bool utf8) {
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decoder(bytes);
    if (utf8 || !decoder.hasError())
        return text;
#ifdef Q_OS_WIN
    const int size = MultiByteToWideChar(CP_OEMCP, 0, bytes.constData(), int(bytes.size()), nullptr, 0);
    if (size > 0) {
        QString out(size, Qt::Uninitialized);
        MultiByteToWideChar(CP_OEMCP, 0, bytes.constData(), int(bytes.size()),
                            reinterpret_cast<wchar_t*>(out.data()), size);
        return out;
    }
#endif
    return QString::fromLatin1(bytes);
}

// Windows marca lo bajado de Internet, y al sacar algo de un ZIP la marca pasa a
// lo que sale: sin ella, un programa de dentro se abriría sin avisar.
void copyMark(const QString& from, const QString& to) {
#ifdef Q_OS_WIN
    QFile mark(from + QStringLiteral(":Zone.Identifier"));
    if (!mark.open(QIODevice::ReadOnly))
        return;
    QFile out(to + QStringLiteral(":Zone.Identifier"));
    if (out.open(QIODevice::WriteOnly))
        out.write(mark.read(4096));
#else
    Q_UNUSED(from);
    Q_UNUSED(to);
#endif
}

}

QString zipEntryName(QString given) {
    static const QRegularExpression forbidden(QStringLiteral("[:*?\"<>|\\x00-\\x1f]"));
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\\.|$)"),
                                           QRegularExpression::CaseInsensitiveOption);
    given.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList parts;
    for (QString part : given.split(QLatin1Char('/'))) {
        part = part.replace(forbidden, QStringLiteral(" ")).simplified();
        while (part.endsWith(QLatin1Char('.')) || part.endsWith(QLatin1Char(' ')))
            part.chop(1);
        if (device.match(part).hasMatch())
            part.prepend(QLatin1Char('_'));
        if (!part.isEmpty())
            parts.append(part);
    }
    return parts.join(QLatin1Char('/'));
}

bool ZipReader::fail(const QString& why) {
    m_error = why;
    return false;
}

qint64 ZipReader::total() const {
    qint64 out = 0;
    for (const Entry& entry : m_entries)
        out += entry.size;
    return out;
}

bool ZipReader::open(const QString& path) {
    m_entries.clear();
    m_left = 0;
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly))
        return fail(m_file.errorString());
    // El final del índice va al final, detrás de lo que diga el comentario.
    const qint64 length = m_file.size();
    const qint64 tailSize = qMin<qint64>(length, 22 + 0xffff);
    m_file.seek(length - tailSize);
    const QByteArray tail = m_file.read(tailSize);
    const qsizetype end = tail.lastIndexOf(QByteArray("PK\x05\x06", 4));
    if (end < 0 || end + 22 > tail.size())
        return fail(QStringLiteral("it is not a ZIP file, or it is damaged"));
    const int count = u16(tail, end + 10);
    const qint64 indexSize = u32(tail, end + 12), indexAt = u32(tail, end + 16);
    if (count == 0xffff || indexAt == 0xffffffffLL)
        return fail(QStringLiteral("it is too large a ZIP (ZIP64)"));
    if (count > kMaxFiles)
        return fail(QStringLiteral("it has too many files (%1)").arg(count));
    if (indexAt + indexSize > length || !m_file.seek(indexAt))
        return fail(QStringLiteral("it is damaged"));
    const QByteArray index = m_file.read(indexSize);

    QSet<QString> used;
    qsizetype at = 0;
    for (int i = 0; i < count; ++i) {
        if (at + 46 > index.size() || u32(index, at) != 0x02014b50)
            return fail(QStringLiteral("it is damaged"));
        const quint16 flags = u16(index, at + 8);
        const quint16 nameSize = u16(index, at + 28);
        const qsizetype next = at + 46 + nameSize + u16(index, at + 30) + u16(index, at + 32);
        if (next > index.size())
            return fail(QStringLiteral("it is damaged"));
        const QByteArray raw = index.mid(at + 46, nameSize);
        const quint16 mode = u16(index, at + 40);  // los permisos, si se hizo en Unix
        const bool unixMade = u16(index, at + 4) >> 8 == 3;
        Entry entry;
        entry.name = zipEntryName(nameFrom(raw, flags & 0x0800));
        entry.method = u16(index, at + 10);
        entry.crc = u32(index, at + 16);
        entry.packed = u32(index, at + 20);
        entry.size = u32(index, at + 24);
        entry.offset = u32(index, at + 42);
        entry.runnable = unixMade && (mode & 0111);
        at = next;
        if (raw.endsWith('/') || raw.endsWith('\\'))
            continue;
        if (flags & 1)
            return fail(QStringLiteral("it is protected with a password"));
        if (entry.packed == 0xffffffffLL || entry.size == 0xffffffffLL || entry.offset == 0xffffffffLL)
            return fail(QStringLiteral("it is too large a ZIP (ZIP64)"));
        // Un enlace llevaría a otro sitio del equipo.
        if (entry.name.isEmpty() || (unixMade && (mode & 0170000) == 0120000)) {
            ++m_left;
            continue;
        }
        if (entry.method != 0 && entry.method != 8)
            return fail(QStringLiteral("it is compressed in a way that cannot be opened here"));
        // Dos que en Windows serían el mismo fichero: el segundo, fuera.
        if (used.contains(entry.name.toCaseFolded())) {
            ++m_left;
            continue;
        }
        used.insert(entry.name.toCaseFolded());
        m_entries.append(entry);
    }
    if (total() > kMaxBytes)
        return fail(QStringLiteral("it would take %1 unpacked, which is too much").arg(sizeText(total())));
    return true;
}

bool ZipReader::copy(const Entry& entry, QIODevice* out, const std::function<bool()>& stopped) {
    if (!m_file.seek(entry.offset))
        return false;
    const QByteArray local = m_file.read(30);
    if (local.size() != 30 || u32(local, 0) != 0x04034b50 ||
        !m_file.seek(entry.offset + 30 + u16(local, 26) + u16(local, 28)))
        return false;
    uLong crc = ::crc32(0, nullptr, 0);
    qint64 left = entry.packed, made = 0;
    const auto put = [&](const char* data, qint64 size) {
        made += size;
        crc = ::crc32(crc, reinterpret_cast<const Bytef*>(data), uInt(size));
        // Más de lo que dice que ocupa: miente, y puede no acabar nunca.
        return made <= entry.size && out->write(data, size) == size;
    };
    z_stream stream{};
    // Sin la cabecera de zlib, que un ZIP no lleva.
    if (entry.method == 8 && inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return false;
    bool ok = true, ended = entry.method == 0;
    QByteArray buffer(kChunk, Qt::Uninitialized);
    while (ok && left > 0) {
        if (stopped && stopped()) {
            ok = false;
            break;
        }
        QByteArray in = m_file.read(qMin(left, kChunk));
        if (in.isEmpty()) {
            ok = false;
            break;
        }
        left -= in.size();
        if (entry.method == 0) {
            ok = put(in.constData(), in.size());
            continue;
        }
        stream.next_in = reinterpret_cast<Bytef*>(in.data());
        stream.avail_in = uInt(in.size());
        do {
            stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
            stream.avail_out = uInt(buffer.size());
            const int status = inflate(&stream, Z_NO_FLUSH);
            ok = (status == Z_OK || status == Z_STREAM_END || status == Z_BUF_ERROR) &&
                 put(buffer.constData(), buffer.size() - stream.avail_out);
            ended = status == Z_STREAM_END;
        } while (ok && !ended && stream.avail_out == 0);
        if (ended)
            break;
    }
    if (entry.method == 8)
        inflateEnd(&stream);
    // Un fichero vacío comprimido no trae nada que leer.
    ended = ended || (entry.size == 0 && entry.packed == 0);
    return ok && ended && made == entry.size && quint32(crc) == entry.crc;
}

QByteArray ZipReader::read(const Entry& entry, qint64 most) {
    QByteArray bytes;
    QBuffer out(&bytes);
    out.open(QIODevice::WriteOnly);
    if (entry.size > most || !copy(entry, &out, {}))
        return {};
    return bytes;
}

bool ZipReader::extract(const Entry& entry, const QString& path, const std::function<bool()>& stopped) {
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return fail(out.errorString());
    if (!copy(entry, &out, stopped) || !out.flush()) {
        const QString why = out.error() != QFileDevice::NoError ? out.errorString() : QStringLiteral("it is damaged");
        out.close();
        out.remove();
        return fail(why);
    }
    out.close();
#ifndef Q_OS_WIN
    if (entry.runnable)
        out.setPermissions(out.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
#endif
    copyMark(m_file.fileName(), path);
    return true;
}

QString describeZip(const QString& path, QString* error) {
    ZipReader zip;
    if (!zip.open(path)) {
        *error = zip.error();
        return {};
    }
    const QList<ZipReader::Entry>& entries = zip.entries();
    if (entries.isEmpty()) {
        *error = QStringLiteral("it is empty");
        return {};
    }
    QString out = kHeading + QDir::cleanPath(path) +
                  QStringLiteral("\n%1 files, %2 unpacked. This is only the list of what it has, not its text: to read "
                                 "it or work on it, unpack it first with your tool for that.\n")
                      .arg(entries.size()).arg(sizeText(zip.total()));
    for (qsizetype i = 0; i < entries.size() && i < kListed; ++i)
        out += QStringLiteral("- %1 (%2)\n").arg(entries.at(i).name, sizeText(entries.at(i).size));
    if (entries.size() > kListed)
        out += QStringLiteral("… and %1 more\n").arg(entries.size() - kListed);
    return out.trimmed();
}

QString zipOfDescription(const QString& text) {
    if (!text.startsWith(kHeading))
        return {};
    const QString path = text.mid(kHeading.size()).section(QLatin1Char('\n'), 0, 0);
    // Un texto cualquiera puede empezar así: vale si es la lista de ese ZIP.
    QString error;
    return QFileInfo(path).isFile() && describeZip(path, &error) == text ? path : QString();
}

Unpacked unpackZip(const QString& path, const QString& parent, const std::function<bool()>& stopped,
                   const std::function<void(int, int)>& progress) {
    Unpacked out;
    ZipReader zip;
    if (!zip.open(path)) {
        out.error = zip.error();
        return out;
    }
    QList<ZipReader::Entry> entries = zip.entries();
    if (entries.isEmpty()) {
        out.error = QStringLiteral("it is empty");
        return out;
    }
    // Todo dentro de una sola carpeta: esa es la del proyecto.
    const QString top = entries.first().name.section(QLatin1Char('/'), 0, 0) + QLatin1Char('/');
    const bool single = std::all_of(entries.cbegin(), entries.cend(),
                                    [&](const ZipReader::Entry& entry) { return entry.name.startsWith(top); });
    if (single)
        for (ZipReader::Entry& entry : entries)
            entry.name.remove(0, top.size());
    std::stable_sort(entries.begin(), entries.end(), [](const ZipReader::Entry& a, const ZipReader::Entry& b) {
        return a.name.count(QLatin1Char('/')) < b.name.count(QLatin1Char('/'));
    });

    const QString name = single ? top.chopped(1) : zipEntryName(QFileInfo(path).completeBaseName());
    const QDir place(parent);
    const QString base = name.isEmpty() ? QStringLiteral("ZIP") : name;
    QString folder = place.filePath(base);
    for (int n = 2; QFileInfo::exists(folder); ++n)
        folder = place.filePath(QStringLiteral("%1 (%2)").arg(base).arg(n));
    if (!QDir().mkpath(folder)) {
        out.error = QStringLiteral("the folder %1 could not be created").arg(native(folder));
        return out;
    }
    const auto undo = [&](const QString& why) {
        QDir(folder).removeRecursively();
        out = {};
        out.error = why;
        return out;
    };
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (progress)
            progress(int(i), int(entries.size()));
        const ZipReader::Entry& entry = entries.at(i);
        const QString target = folder + QLatin1Char('/') + entry.name;
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !zip.extract(entry, target, stopped))
            return undo(stopped && stopped() ? QStringLiteral("the person stopped it")
                                             : QStringLiteral("%1: %2").arg(entry.name, zip.error().isEmpty()
                                                                                             ? QStringLiteral("its folder could not be created")
                                                                                             : zip.error()));
        out.files.append(entry.name);
        out.bytes += entry.size;
    }
    out.folder = folder;
    out.left = zip.left();
    return out;
}

}
