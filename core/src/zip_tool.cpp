#include "zip_tool.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>

#include "hexcore/desk.hpp"
#include "hexcore/document_writer.hpp"
#include "hexcore/message_model.hpp"
#include "zip_reader.hpp"
#include "zip_writer.hpp"

namespace hexcore::detail {

namespace {

// Lo más que escribe el modelo en un ZIP, como en un documento.
const int kMaxChars = 200000;
const int kMaxEntries = 2000;
// Los que se le nombran al modelo.
const int kNamed = 60;

// La carpeta de un proyecto que está en la mesa: la que tiene todos sus
// ficheros, si es de las que hace Hex (de un ZIP, de lo creado en el chat).
QString projectFolder(const Desk& desk) {
    const QStringList files = desk.files();
    QString folder = files.isEmpty() ? QString() : QFileInfo(files.first()).path();
    for (const QString& file : files)
        while (!folder.isEmpty() && !file.startsWith(folder + QLatin1Char('/'))) {
            const qsizetype slash = folder.lastIndexOf(QLatin1Char('/'));
            folder = slash > 0 ? folder.left(slash) : QString();
        }
    const QString home = QDir::cleanPath(Desk::homeFolder()) + QLatin1Char('/');
    if (!folder.startsWith(home, Qt::CaseInsensitive))
        return {};
    // Lo de la mesa puede estar todo en una subcarpeta: la del proyecto es la de fuera.
    return home + folder.mid(home.size()).section(QLatin1Char('/'), 0, 0);
}

QString namesOf(const QJsonArray& entries) {
    QStringList out;
    for (const QJsonValue& entry : entries) {
        if (out.size() == kNamed)
            return out.join(QStringLiteral(", ")) + QStringLiteral(" and %1 more").arg(entries.size() - kNamed);
        out.append(entry[QLatin1String("name")].toString());
    }
    return out.join(QStringLiteral(", "));
}

// La lista de `value`, que algún modelo da como un texto con el JSON dentro o
// con un solo elemento suelto.
QJsonArray listOf(const QJsonValue& value) {
    if (value.isArray())
        return value.toArray();
    if (value.isObject())
        return QJsonArray{value};
    const QString text = value.toString().trimmed();
    if (const QJsonDocument inside = QJsonDocument::fromJson(text.toUtf8()); inside.isArray())
        return inside.array();
    return text.isEmpty() ? QJsonArray() : QJsonArray{text};
}

// Lo que escribe el modelo: un PDF o un Word se hacen con su Markdown; lo
// demás va tal cual.
QJsonObject written(const QString& name, const QString& content) {
    const QFileInfo file(name);
    const QString suffix = file.suffix().toLower();
    if (suffix == QLatin1String("pdf") || suffix == QLatin1String("docx"))
        return {{QStringLiteral("name"), name},
                {QStringLiteral("format"), suffix},
                {QStringLiteral("title"), file.completeBaseName()},
                {QStringLiteral("content"), content}};
    const bool markdown = suffix == QLatin1String("md") || suffix == QLatin1String("markdown");
    return {{QStringLiteral("name"), name}, {QStringLiteral("text"), markdown ? content : codeText(content)}};
}

// Mete uno en el ZIP. Devuelve por qué no se pudo; vacío si fue bien.
QString addEntry(ZipWriter* zip, const QJsonObject& entry) {
    const auto text = [&](const char* key) { return entry.value(QLatin1String(key)).toString(); };
    if (const QString source = text("path"); !source.isEmpty())
        return zip->addFile(text("name"), source) ? QString() : zip->error();
    if (const QString format = text("format"); !format.isEmpty()) {
        const QTemporaryDir folder;
        const QString file = folder.filePath(QStringLiteral("document.") + format);
        const QString why = writeDocument(format, text("title"), text("content"), file);
        if (!why.isEmpty())
            return why;
        return zip->addFile(text("name"), file) ? QString() : zip->error();
    }
    return zip->add(text("name"), text("text").toUtf8()) ? QString() : zip->error();
}

}

QJsonArray worksOf(const MessageModel& messages, const Desk* desk) {
    QList<QJsonObject> works;
    const auto put = [&](const QJsonObject& work) {
        const auto same = std::find_if(works.begin(), works.end(), [&](const QJsonObject& other) {
            return other.value(QLatin1String("name")) == work.value(QLatin1String("name"));
        });
        if (same == works.end())
            works.append(work);
        else
            *same = work;
    };
    int images = 0;
    for (int row = 0; row < messages.rowCount(); ++row) {
        const QModelIndex index = messages.index(row);
        for (const QVariant& value : index.data(MessageModel::FilesRole).toList()) {
            const QVariantMap file = value.toMap();
            const QString format = file.value(QStringLiteral("format")).toString();
            if (file.value(QStringLiteral("document")).toBool() && format != QLatin1String("zip"))
                put({{QStringLiteral("name"), file.value(QStringLiteral("name")).toString()},
                     {QStringLiteral("format"), format},
                     {QStringLiteral("title"), file.value(QStringLiteral("title")).toString()},
                     {QStringLiteral("content"), file.value(QStringLiteral("content")).toString()}});
        }
        for (const QVariant& value : index.data(MessageModel::GeneratedRole).toList()) {
            const QVariantMap image = value.toMap();
            const QString path = image.value(QStringLiteral("path")).toString();
            if (image.value(QStringLiteral("pending")).toBool() || path.isEmpty())
                continue;
            ++images;  // cuenta aunque se haya borrado: las demás no cambian de nombre
            if (QFileInfo::exists(path))
                put({{QStringLiteral("name"),
                      QStringLiteral("image-%1.%2").arg(images).arg(QFileInfo(path).suffix())},
                     {QStringLiteral("path"), path}});
        }
    }
    // Un proyecto, entero y con sus carpetas (también las imágenes, que en la mesa
    // no están); si no, los ficheros de la mesa.
    if (const QString project = desk ? projectFolder(*desk) : QString(); !project.isEmpty()) {
        QDirIterator it(project, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        for (int count = 0; it.hasNext() && count < kMaxEntries; ++count) {
            const QString path = it.next();
            put({{QStringLiteral("name"), QDir(project).relativeFilePath(path)}, {QStringLiteral("path"), path}});
        }
    } else if (desk) {
        for (const QString& path : desk->files())
            if (QFileInfo::exists(path))
                put({{QStringLiteral("name"), zipEntryName(desk->label(path))}, {QStringLiteral("path"), path}});
    }
    QJsonArray out;
    for (const QJsonObject& work : std::as_const(works))
        out.append(work);
    return out;
}

QString writeZip(const QString& content, const QString& path) {
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        return out.errorString();
    ZipWriter zip(&out);
    for (const QJsonValue& entry : QJsonDocument::fromJson(content.toUtf8()).array())
        if (const QString why = addEntry(&zip, entry.toObject()); !why.isEmpty())
            return QStringLiteral("%1: %2").arg(entry[QLatin1String("name")].toString(), why);
    if (!zip.finish())
        return zip.error();
    return out.commit() ? QString() : out.errorString();
}

QJsonArray ZipTool::declarations() const {
    const auto text = [](const QString& description) {
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                           {QStringLiteral("description"), description}};
    };
    const auto list = [](const QJsonObject& items, const QString& description) {
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                           {QStringLiteral("items"), items},
                           {QStringLiteral("description"), description}};
    };
    const QJsonObject file{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"),
         QJsonObject{{QStringLiteral("name"),
                      text(QStringLiteral("Its name with extension, and its folder if it has one: css/style.css."))},
                     {QStringLiteral("content"),
                      text(QStringLiteral("All its text (Markdown for .pdf and .docx)."))}}},
        {QStringLiteral("required"), QJsonArray{QStringLiteral("name"), QStringLiteral("content")}}};
    const QJsonObject properties{
        {QStringLiteral("name"),
         text(QStringLiteral("The name of the ZIP, without extension, in the person's language."))},
        {QStringLiteral("files"), list(file, QStringLiteral("New files that you write now, whole."))},
        {QStringLiteral("include"),
         list(QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}},
              QStringLiteral("Names of what this conversation already has: documents you created, files of the desk, "
                             "and images (image-1.png is the first one, image-2.png the next). [\"all\"] for "
                             "everything. Do not write their content again."))}};
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("create_zip")},
                     {QStringLiteral("description"),
                      QStringLiteral("Creates a ZIP for the person with several files: new ones that you write, what "
                                     "was already made in this conversation, or both. It appears under your answer "
                                     "with a button to save it.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"), properties},
                                  {QStringLiteral("required"), QJsonArray{QStringLiteral("name")}}}}}}}};
}

QString ZipTool::instructions() const {
    return QStringLiteral(
        "Only when the person asks for a ZIP, or to pack or compress things, call create_zip, directly and without "
        "asking for permission. Never make or offer a ZIP on your own: a project of several files goes in separate "
        "files with create_document. Put in files only "
        "what does not exist yet, and in include the names of what was already made here. Afterwards say in one "
        "sentence what it has inside; do not paste the files again.\n");
}

ToolActivity ZipTool::writing() const {
    return {tr("Packing the files…"), QStringLiteral("document")};
}

ToolActivity ZipTool::running(const ToolCall&) const {
    return writing();
}

ToolActivity ZipTool::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("document")};
}

QString ZipTool::unavailable() const {
    return QStringLiteral("Error: a ZIP cannot be created in this message. Answer without it.");
}

void ZipTool::run(const ToolCall& call, const ToolContext&) {
    const auto refuse = [&](const QString& why) {
        emit finished(failure(call, QStringLiteral("Error: no ZIP was created: ") + why));
    };
    QJsonArray entries;
    QSet<QString> used;
    const auto put = [&](QJsonObject entry) {
        // Dos con el mismo nombre no caben: el segundo lleva un número.
        const QString name = entry.value(QLatin1String("name")).toString();
        const qsizetype slash = name.lastIndexOf(QLatin1Char('/')) + 1;
        QString free = name;
        for (int n = 2; used.contains(free.toCaseFolded()); ++n)
            free = name.left(slash) + QString::number(n) + QLatin1Char(' ') + name.mid(slash);
        used.insert(free.toCaseFolded());
        entry.insert(QStringLiteral("name"), free);
        entries.append(entry);
    };

    qsizetype chars = 0;
    for (const QJsonValue& value : listOf(call.arguments.value(QLatin1String("files")))) {
        const QString name = zipEntryName(value[QLatin1String("name")].toString());
        const QString content = value[QLatin1String("content")].toString();
        if (name.isEmpty() || content.isEmpty()) {
            refuse(QStringLiteral("each of files needs its name and its whole content. For something already made in "
                                  "this conversation, put its name in include."));
            return;
        }
        chars += content.size();
        put(written(name, content));
    }

    const QJsonArray works = m_works();
    QSet<QString> taken;
    QStringList missing;
    for (const QJsonValue& value : listOf(call.arguments.value(QLatin1String("include")))) {
        const QString name = value.toString().trimmed();
        const bool all = name.compare(QLatin1String("all"), Qt::CaseInsensitive) == 0;
        bool found = false;
        for (const QJsonValue& work : works) {
            const QString its = work[QLatin1String("name")].toString();
            if (!all && its.compare(name, Qt::CaseInsensitive) != 0 &&
                its.section(QLatin1Char('/'), -1).compare(name, Qt::CaseInsensitive) != 0)
                continue;
            found = true;
            if (!taken.contains(its))
                put(work.toObject());
            taken.insert(its);
        }
        if (!found && !all && !name.isEmpty())
            missing.append(name);
    }
    if (!missing.isEmpty() || entries.isEmpty()) {
        refuse((missing.isEmpty() ? QStringLiteral("there is nothing to put in it.")
                                  : QStringLiteral("this conversation does not have: %1.")
                                        .arg(missing.join(QStringLiteral(", ")))) +
               QStringLiteral(" It has: %1. For a new file, put its name and content in files.")
                   .arg(works.isEmpty() ? QStringLiteral("nothing yet") : namesOf(works)));
        return;
    }
    if (chars > kMaxChars || entries.size() > kMaxEntries) {
        refuse(QStringLiteral("at most %1 characters written by you and %2 files.").arg(kMaxChars).arg(kMaxEntries));
        return;
    }

    static const QRegularExpression suffix(QStringLiteral("\\.zip$"), QRegularExpression::CaseInsensitiveOption);
    const QString file = documentFileName(
        call.arguments.value(QLatin1String("name")).toString().trimmed().remove(suffix), QStringLiteral("zip"));
    ToolResult result = resultFor(call);
    result.extra.insert(QStringLiteral("document"),
                        QJsonObject{{QStringLiteral("name"), file},
                                    {QStringLiteral("format"), QStringLiteral("zip")},
                                    {QStringLiteral("title"), QFileInfo(file).completeBaseName()},
                                    {QStringLiteral("content"),
                                     QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact))}});
    result.text = QStringLiteral("The ZIP \"%1\" was created and is offered to the person under your answer, with a "
                                 "button to save it. Inside (%2): %3.")
                      .arg(file, QString::number(entries.size()), namesOf(entries));
    emit finished(result);
}

}
