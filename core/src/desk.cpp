#include "hexcore/desk.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QUrl>

#include <algorithm>

#include "code_outline.hpp"
#include "desk_text.hpp"
#include "hexcore/conversation_store.hpp"
#include "hexcore/document.hpp"
#include "hexcore/file_preview.hpp"
#include "office_text.hpp"
#include "project_notes.hpp"

namespace hexcore {

namespace {

Qt::CaseSensitivity pathCase() {
#ifdef Q_OS_WIN
    return Qt::CaseInsensitive;
#else
    return Qt::CaseSensitive;
#endif
}

// Lo que no puede llevar un nombre de fichero.
const QRegularExpression kForbidden(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1F]"));

QString cleanPath(const QString& pathOrUrl) {
    const QString local = pathOrUrl.startsWith(QLatin1String("file:")) ? QUrl(pathOrUrl).toLocalFile() : pathOrUrl;
    return local.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(local).absoluteFilePath());
}

// Un PDF, un Word o un Excel: se lee su texto, pero no se escribe encima.
bool onlyRead(const QString& path) {
    return path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive) || detail::isOfficeName(path);
}

// Cómo está escrito un fichero de texto, para escribirlo igual.
struct Encoding {
    enum Kind { Utf8, Utf8Bom, Utf16Le, Utf16Be, Latin1 } kind = Utf8;
    bool crlf = false;
};

// Los bytes de un fichero de texto como texto con «\n»; false si no es texto.
bool decode(const QByteArray& bytes, QString* text, Encoding* encoding) {
    Encoding found;
    QString decoded;
    if (bytes.startsWith("\xEF\xBB\xBF")) {
        found.kind = Encoding::Utf8Bom;
        decoded = QString::fromUtf8(bytes.mid(3));
    } else if (bytes.startsWith("\xFF\xFE") || bytes.startsWith("\xFE\xFF")) {
        const bool little = bytes.startsWith("\xFF\xFE");
        found.kind = little ? Encoding::Utf16Le : Encoding::Utf16Be;
        QStringDecoder utf16(little ? QStringDecoder::Utf16LE : QStringDecoder::Utf16BE);
        decoded = utf16(bytes.mid(2));
    } else {
        // Un cero no está en un texto: es un Word, una imagen, un programa.
        if (bytes.left(8192).contains('\0'))
            return false;
        QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
        decoded = utf8(bytes);
        if (utf8.hasError()) {
            found.kind = Encoding::Latin1;
            decoded = QString::fromLatin1(bytes);
        }
    }
    found.crlf = decoded.contains(QLatin1String("\r\n"));
    decoded.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    *text = decoded;
    if (encoding)
        *encoding = found;
    return true;
}

QByteArray encode(QString text, const Encoding& encoding) {
    if (encoding.crlf)
        text.replace(QLatin1Char('\n'), QLatin1String("\r\n"));
    switch (encoding.kind) {
    case Encoding::Utf8Bom:
        return QByteArray("\xEF\xBB\xBF") + text.toUtf8();
    case Encoding::Utf16Le:
    case Encoding::Utf16Be: {
        const bool little = encoding.kind == Encoding::Utf16Le;
        QStringEncoder utf16(little ? QStringEncoder::Utf16LE : QStringEncoder::Utf16BE);
        return QByteArray(little ? "\xFF\xFE" : "\xFE\xFF") + QByteArray(utf16(text));
    }
    case Encoding::Latin1: {
        // Lo que no quepa en Latin-1 obliga a pasarlo a UTF-8.
        for (const QChar c : std::as_const(text))
            if (c.unicode() > 0xFF)
                return text.toUtf8();
        return text.toLatin1();
    }
    case Encoding::Utf8:
        break;
    }
    return text.toUtf8();
}

bool readBytes(const QString& path, QByteArray* bytes, QString* why) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *why = QStringLiteral("cannot open it: %1").arg(file.errorString());
        return false;
    }
    *bytes = file.readAll();
    return true;
}

bool writeBytes(const QString& path, const QByteArray& bytes, QString* why) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        *why = QStringLiteral("cannot write it: %1").arg(file.errorString());
        return false;
    }
    return true;
}

}

Desk::Desk(QObject* parent) : QAbstractListModel(parent) {}

void Desk::setStore(ConversationStore* store) { m_store = store; }

void Desk::open(qint64 conversation) {
    beginResetModel();
    m_files.clear();
    ++m_opened;
    m_conversation = conversation;
    if (m_store && conversation > 0)
        for (const QString& path : m_store->deskFiles(conversation)) {
            Entry entry{path};
            look(entry);
            m_files.append(entry);
        }
    endResetModel();
    emit countChanged();
}

void Desk::attach(qint64 conversation) {
    if (m_conversation == conversation)
        return;
    m_conversation = conversation;
    save();
}

QString Desk::add(const QString& pathOrUrl) {
    const QString path = cleanPath(pathOrUrl);
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile())
        return tr("%1 is not a file.").arg(info.fileName().isEmpty() ? pathOrUrl : info.fileName());
    if (rowOf(path) >= 0)
        return {};
    QString text, why;
    if (!read(path, &text, &why))
        return tr("%1 is not a text file. The desk works with text and Markdown files, and reads PDF, Word and Excel files.")
            .arg(info.fileName());
    Entry entry{path};
    look(entry);
    beginInsertRows({}, int(m_files.size()), int(m_files.size()));
    m_files.append(entry);
    endInsertRows();
    save();
    emit countChanged();
    return {};
}

QStringList Desk::addAll(const QStringList& paths) {
    QStringList added;
    QList<Entry> entries;
    for (const QString& given : paths) {
        Entry entry{cleanPath(given)};
        QString text, why;
        if (rowOf(entry.path) >= 0 || !QFileInfo(entry.path).isFile() || !read(entry.path, &text, &why))
            continue;
        look(entry);
        entries.append(entry);
        added.append(entry.path);
    }
    if (entries.isEmpty())
        return added;
    beginInsertRows({}, int(m_files.size()), int(m_files.size() + entries.size()) - 1);
    m_files.append(entries);
    endInsertRows();
    save();
    emit countChanged();
    return added;
}

QString Desk::homeFolder() {
    // Las pruebas ponen otra: no escriben en los Documentos de nadie.
    if (const QString other = qEnvironmentVariable("HEXCORE_DESK_HOME"); !other.isEmpty())
        return other;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("Hex"));
}

void Desk::remove(const QString& path) {
    const qsizetype row = rowOf(cleanPath(path));
    if (row < 0)
        return;
    beginRemoveRows({}, int(row), int(row));
    m_files.removeAt(row);
    endRemoveRows();
    save();
    emit countChanged();
}

QStringList Desk::files() const {
    QStringList paths;
    for (const Entry& entry : m_files)
        paths.append(entry.path);
    return paths;
}

void Desk::refresh(bool dropGone) {
    QStringList changed, gone;
    for (qsizetype i = 0; i < m_files.size(); ++i) {
        Entry& entry = m_files[i];
        const QFileInfo info(entry.path);
        if (dropGone && !info.exists() && QFileInfo::exists(info.absolutePath())) {
            gone.append(entry.path);
            continue;
        }
        if (info.lastModified() == entry.modified && (info.exists() ? info.size() : -1) == entry.size)
            continue;
        look(entry);
        emit dataChanged(index(int(i)), index(int(i)));
        changed.append(entry.path);
    }
    for (const QString& path : std::as_const(gone))
        remove(path);
    for (const QString& path : std::as_const(changed))
        emit fileChanged(path);
}

void Desk::look(Entry& entry) const {
    const QFileInfo info(entry.path);
    entry.modified = info.lastModified();
    entry.size = info.exists() ? info.size() : -1;
    entry.editable = !onlyRead(entry.path);
    QString text, why;
    if (!read(entry.path, &text, &why)) {
        entry.words = 0;
        entry.headings.clear();
        return;
    }
    entry.words = detail::wordCount(text);
    const QString language = FilePreview::language(entry.path);
    entry.headings = language.isEmpty() || language == QLatin1String("markdown") ? detail::headings(text) : detail::outline(text);
}

QString Desk::overview(int maxChars, const QString& folder) const {
    // Vacía también se dice: el modelo puede tener delante un índice de antes.
    if (m_files.isEmpty())
        return overviewStart() + QStringLiteral(" there are no files on it now.]");
    const QString head = overviewStart() + QStringLiteral(
        " files the person is working on with you. You only have what you read of them: desk_read reads a "
        "file (a section, some lines or what matches a word), desk_edit changes one piece of it%1.%2")
        .arg(folder.isEmpty() ? QStringLiteral(", desk_write rewrites it whole and desk_create makes a new file")
                              : QStringLiteral(" and desk_write rewrites it whole"),
             folder.isEmpty() ? QString()
                              : QStringLiteral(" Their folder is %1.").arg(QDir::toNativeSeparators(folder)));
    const auto named = [&](const Entry& entry) {
        if (folder.isEmpty())
            return label(entry.path);
        const QString inside = QDir(folder).relativeFilePath(entry.path);
        return inside.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(inside)
                   ? QDir::toNativeSeparators(entry.path) : inside;
    };
    // Cuantos más títulos, mejor sabe dónde está cada cosa; si no caben, menos.
    for (int most = 40; most >= 0; most = most > 5 ? most / 2 : most - 1) {
        QString out = head;
        qsizetype fits = 0, listed = 0;   // hasta dónde caben, con sitio para decir cuántos no
        for (const Entry& entry : m_files) {
            if (out.size() <= maxChars - 120) {
                fits = out.size();
                listed = &entry - m_files.constData();
            }
            // Las notas del agente van aparte, enteras (agent_desk).
            if (!folder.isEmpty() && QFileInfo(entry.path).fileName() == detail::kNotesFile) {
                out += QStringLiteral("\n- %1 (your plan and notes)").arg(named(entry));
                continue;
            }
            if (entry.size < 0) {
                out += QStringLiteral("\n- %1 (it is not there now)").arg(named(entry));
                continue;
            }
            out += QStringLiteral("\n- %1 (%2 words%3)")
                       .arg(named(entry))
                       .arg(entry.words)
                       .arg(entry.editable ? QString() : QStringLiteral(", read only"));
            if (most > 0 && !entry.headings.isEmpty()) {
                QStringList shown = entry.headings.mid(0, most);
                if (entry.headings.size() > most)
                    shown.append(QStringLiteral("… %1 more").arg(entry.headings.size() - most));
                out += QStringLiteral("\n  ") + shown.join(QStringLiteral(" · "));
            }
        }
        out += QLatin1Char(']');
        if (out.size() <= maxChars)
            return out;
        if (most == 0)
            return out.left(fits) + QStringLiteral("\n- … and %1 more files on the desk, not named here for lack of room.]")
                                        .arg(m_files.size() - listed);
    }
    return {};
}

QString Desk::find(const QString& name) const {
    const QString wanted = name.trimmed();
    if (wanted.isEmpty())
        return {};
    for (const Entry& entry : m_files)
        if (label(entry.path).compare(wanted, pathCase()) == 0)
            return entry.path;
    const QString asPath = cleanPath(wanted);
    for (const Entry& entry : m_files)
        if (entry.path.compare(asPath, pathCase()) == 0)
            return entry.path;
    // Con parte de sus carpetas («src/main.cpp»).
    const QString inside = QLatin1Char('/') + QDir::fromNativeSeparators(wanted);
    QStringList under;
    for (const Entry& entry : m_files)
        if (entry.path.endsWith(inside, pathCase()))
            under.append(entry.path);
    if (under.size() == 1)
        return under.first();
    // El nombre a secas, si solo hay uno así.
    QString only;
    for (const Entry& entry : m_files)
        if (QFileInfo(entry.path).fileName().compare(QFileInfo(wanted).fileName(), pathCase()) == 0) {
            if (!only.isEmpty())
                return {};
            only = entry.path;
        }
    return only;
}

QString Desk::label(const QString& path) const {
    QString name = QFileInfo(path).fileName();
    const auto same = [&] {
        return std::count_if(m_files.cbegin(), m_files.cend(), [&](const Entry& entry) {
            return entry.path.endsWith(QLatin1Char('/') + name, pathCase());
        });
    };
    QDir folder = QFileInfo(path).dir();
    while (same() > 1 && !folder.isRoot() && !folder.dirName().isEmpty()) {
        name = folder.dirName() + QLatin1Char('/') + name;
        folder.setPath(QFileInfo(folder.path()).path());
    }
    return name;
}

bool Desk::editable(const QString& path) const {
    const qsizetype row = rowOf(path);
    return row >= 0 && m_files.at(row).editable;
}

bool Desk::read(const QString& path, QString* text, QString* why) const {
    if (onlyRead(path)) {
        Document document;
        if (!loadDocument(path, &document, why))
            return false;
        *text = document.text;
        return true;
    }
    QByteArray bytes;
    if (!readBytes(path, &bytes, why))
        return false;
    if (!decode(bytes, text, nullptr)) {
        *why = QStringLiteral("it is not a text file");
        return false;
    }
    return true;
}

bool Desk::write(const QString& path, const QString& text, QString* version, QString* why) {
    return rewrite(path, text, version, true, why);
}

bool Desk::rewrite(const QString& path, const QString& text, QString* version, bool keep, QString* why) {
    QByteArray before;
    if (!readBytes(path, &before, why))
        return false;
    QString old;
    Encoding encoding;
    if (onlyRead(path) || !decode(before, &old, &encoding)) {
        *why = QStringLiteral("it can only be read");
        return false;
    }
    if ((keep && !keepVersion(path, version, why)) || !writeBytes(path, encode(text, encoding), why))
        return false;
    if (const qsizetype row = rowOf(path); row >= 0) {
        look(m_files[row]);
        emit dataChanged(index(int(row)), index(int(row)));
    }
    emit fileChanged(path);
    return true;
}

bool Desk::put(const QString& given, const QString& text, bool keep, QString* why) {
    const QString path = cleanPath(given);
    QString version;
    if (QFileInfo::exists(path)) {
        if (!rewrite(path, text, &version, keep, why))
            return false;
    } else if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !writeBytes(path, text.toUtf8(), why)) {
        return false;
    } else if (rowOf(path) >= 0) {
        refresh();   // estaba en la mesa y lo habían borrado
    }
    add(path);
    return true;
}

QString Desk::projectHome(const QString& project) {
    QString own = QString(project).replace(kForbidden, QStringLiteral(" ")).simplified().left(50).trimmed();
    while (own.endsWith(QLatin1Char('.')) || own.startsWith(QLatin1Char('.')))
        own = own.mid(own.startsWith(QLatin1Char('.')) ? 1 : 0, own.size() - 1).trimmed();
    const QString base = homeFolder() + QLatin1Char('/') + (own.isEmpty() ? QStringLiteral("Hex") : own);
    QString folder = base;
    for (int n = 2; QFileInfo::exists(folder); ++n)
        folder = QStringLiteral("%1 (%2)").arg(base).arg(n);
    return folder;
}

QString Desk::freeName(const QString& name, QString* why, const QString& project) const {
    QString clean = QFileInfo(name.trimmed()).fileName().remove(kForbidden).trimmed();
    if (clean.isEmpty() || (clean.startsWith(QLatin1Char('.')) && !FilePreview::isText(clean))) {
        *why = QStringLiteral("give the file a name");
        return {};
    }
    if (QFileInfo(clean).suffix().isEmpty() && !FilePreview::isText(clean))
        clean += QStringLiteral(".md");
    // Sin ficheros en la mesa, una carpeta suya: no se llenan los Documentos.
    QString folder = !m_files.isEmpty()
                         ? QFileInfo(m_files.first().path).absolutePath()
                         : homeFolder();
    if (m_files.isEmpty() && !project.isEmpty())
        folder = projectHome(project);
    const QFileInfo wanted(QDir(folder).filePath(clean));
    QString target = wanted.absoluteFilePath();
    for (int n = 2; QFileInfo::exists(target); ++n)
        target = wanted.absoluteDir().filePath(QStringLiteral("%1 (%2).%3")
                                                   .arg(wanted.completeBaseName()).arg(n).arg(wanted.suffix()));
    return target;
}

bool Desk::create(const QString& name, const QString& text, const QString& project, QString* path, QString* why) {
    const QString target = freeName(name, why, project);
    if (target.isEmpty())
        return false;
    if (onlyRead(target)) {
        *why = QStringLiteral("a PDF, a Word or an Excel cannot be written here: use a text or Markdown name");
        return false;
    }
    if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !writeBytes(target, text.toUtf8(), why))
        return false;
    *path = QDir::cleanPath(target);
    add(*path);
    return true;
}

bool Desk::adopt(const QString& name, const QString& text, const QString& project, QString* path, QString* why,
                 const std::function<bool(const QString&)>& mayReplace) {
    const QString file = QFileInfo(name.trimmed()).fileName();
    // Con varios que se llaman así no se sabe cuál: es uno nuevo.
    if (const QString there = find(file); !there.isEmpty() && editable(there) &&
                                               (!mayReplace || mayReplace(there))) {
        *path = there;
        QString now, version;
        return (read(*path, &now, why) && now == text) || write(*path, text, &version, why);
    }
    const QString target = freeName(name, why, project);
    if (target.isEmpty() || !QDir().mkpath(QFileInfo(target).absolutePath()) || !writeBytes(target, text.toUtf8(), why))
        return false;
    *path = QDir::cleanPath(target);
    add(*path);
    return true;
}

bool Desk::take(const QString& name, const QByteArray& bytes, QString* path, QString* why) {
    const QString target = freeName(name, why);
    if (target.isEmpty()) {
        *why = tr("The file needs a name.");
        return false;
    }
    if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !writeBytes(target, bytes, why)) {
        *why = tr("%1 could not be saved on the computer.").arg(QFileInfo(target).fileName());
        return false;
    }
    const QString problem = add(target);
    if (!problem.isEmpty()) {
        QFile::remove(target);
        *why = problem;
        return false;
    }
    *path = QDir::cleanPath(target);
    return true;
}

QString Desk::historyFor(const QString& path) const {
    QString root = m_store ? m_store->deskHistoryFolder() : QString();
    if (root.isEmpty())
        root = QDir(QDir::tempPath()).filePath(QStringLiteral("hexcore-desk-history"));
    const QByteArray key = QDir::cleanPath(path).toUtf8();
    return QDir(root).filePath(QString::fromLatin1(
        QCryptographicHash::hash(pathCase() == Qt::CaseInsensitive ? key.toLower() : key, QCryptographicHash::Sha1)
            .toHex()
            .left(16)));
}

bool Desk::keepVersion(const QString& path, QString* version, QString* why) {
    const QDir folder(historyFor(path));
    if (!QDir().mkpath(folder.path())) {
        *why = QStringLiteral("cannot keep a copy of the previous version");
        return false;
    }
    // De qué fichero son, para quien mire la carpeta.
    if (!folder.exists(QStringLiteral("path.txt")))
        writeBytes(folder.filePath(QStringLiteral("path.txt")), path.toUtf8(), why);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    QString id = stamp;
    for (int n = 2; folder.exists(id + QStringLiteral(".bak")); ++n)
        id = stamp + QStringLiteral("-%1").arg(n);
    if (!QFile::copy(path, folder.filePath(id + QStringLiteral(".bak")))) {
        *why = QStringLiteral("cannot keep a copy of the previous version");
        return false;
    }
    // Solo las últimas: los nombres ordenan por fecha.
    const QStringList kept = folder.entryList({QStringLiteral("*.bak")}, QDir::Files, QDir::Name);
    for (qsizetype i = 0; i + kVersions < kept.size(); ++i)
        QFile::remove(folder.filePath(kept.at(i)));
    if (version)
        *version = id;
    return true;
}

QVariantList Desk::versions(const QString& path) const {
    QVariantList list;
    const QDir folder(historyFor(cleanPath(path)));
    const QFileInfoList kept = folder.entryInfoList({QStringLiteral("*.bak")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (const QFileInfo& info : kept)
        list.append(QVariantMap{{QStringLiteral("id"), info.completeBaseName()},
                                // Cuándo se guardó va en el nombre: la copia conserva la
                                // fecha del fichero, no la de guardarla.
                                {QStringLiteral("when"), QDateTime::fromString(info.completeBaseName().left(19),
                                                                               QStringLiteral("yyyyMMdd-HHmmss-zzz"))},
                                {QStringLiteral("size"), info.size()}});
    return list;
}

bool Desk::restore(const QString& path, const QString& version) {
    const QString clean = cleanPath(path);
    const QString saved = QDir(historyFor(clean)).filePath(version + QStringLiteral(".bak"));
    QByteArray bytes;
    QString why;
    if (version.contains(QLatin1Char('/')) || version.contains(QLatin1Char('\\')) || !readBytes(saved, &bytes, &why))
        return false;
    if (!keepVersion(clean, nullptr, &why) || !writeBytes(clean, bytes, &why))
        return false;
    if (const qsizetype row = rowOf(clean); row >= 0) {
        look(m_files[row]);
        emit dataChanged(index(int(row)), index(int(row)));
    }
    emit fileChanged(clean);
    return true;
}

QString Desk::versionCopy(const QString& path, const QString& version) const {
    const QString clean = cleanPath(path);
    QByteArray bytes;
    QString why;
    if (version.contains(QLatin1Char('/')) || version.contains(QLatin1Char('\\'))
        || !readBytes(QDir(historyFor(clean)).filePath(version + QStringLiteral(".bak")), &bytes, &why))
        return {};
    const QDir folder(QDir(historyFor(clean)).filePath(QStringLiteral("view")));
    if (!QDir().mkpath(folder.path()))
        return {};
    const QFileInfo original(clean);
    const QDateTime when = QDateTime::fromString(version.left(19), QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    QString name = original.completeBaseName() + QStringLiteral(" @ ")
                   + (when.isValid() ? when.toString(QStringLiteral("yyyy-MM-dd HH.mm.ss")) : version);
    if (!original.suffix().isEmpty())
        name += QLatin1Char('.') + original.suffix();
    const QString target = folder.filePath(name);
    return writeBytes(target, bytes, &why) ? target : QString();
}

void Desk::save() {
    if (m_store && m_conversation > 0)
        m_store->setDeskFiles(m_conversation, files());
}

qsizetype Desk::rowOf(const QString& path) const {
    for (qsizetype i = 0; i < m_files.size(); ++i)
        if (m_files.at(i).path.compare(path, pathCase()) == 0)
            return i;
    return -1;
}

int Desk::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_files.size()); }

QVariant Desk::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_files.size())
        return {};
    const Entry& entry = m_files.at(index.row());
    switch (role) {
    case PathRole:
        return entry.path;
    case NameRole:
    case Qt::DisplayRole:
        return label(entry.path);
    case ExtensionRole:
        return QFileInfo(entry.path).suffix().toLower();
    case WordsRole:
        return entry.words;
    case ModifiedRole:
        return entry.modified;
    case EditableRole:
        return entry.editable;
    default:
        return {};
    }
}

QHash<int, QByteArray> Desk::roleNames() const {
    return {{PathRole, "path"},           {NameRole, "name"},         {ExtensionRole, "extension"},
            {WordsRole, "words"},         {ModifiedRole, "modified"}, {EditableRole, "editable"}};
}

}
