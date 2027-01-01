#include "hexcore/file_writer.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QUrl>
#include <QVariantMap>

#include "disk_walk.hpp"
#include "hexcore/document_writer.hpp"
#include "hexcore/file_preview.hpp"
#include "hexcore/trash_tool.hpp"

namespace hexcore {

using namespace detail;

namespace {

// Lo más largo que se escribe, como `create_document`.
const int kMaxChars = 200000;

QJsonObject text(const QString& description) {
    return {{QStringLiteral("type"), QStringLiteral("string")}, {QStringLiteral("description"), description}};
}

}

FileWriter::FileWriter(QObject* parent) : ConfirmedTool(parent) {}

ToolInfo FileWriter::info() const {
    return {QStringLiteral("write_files"), tr("Create files"),
            tr("Writes a file where you say (text, Markdown, Word, Excel, PDF or code) and offers it under the answer, "
               "also on the phone. It never overwrites anything, and asks you first."),
            true, QStringLiteral("files"), QStringLiteral("save")};
}

QJsonArray FileWriter::declarations() const {
    return {QJsonObject{
        {QStringLiteral("type"), QStringLiteral("function")},
        {QStringLiteral("function"),
         QJsonObject{{QStringLiteral("name"), QStringLiteral("create_file")},
                     {QStringLiteral("description"),
                      QStringLiteral("Creates a document or a code file on this computer. When you call it, the app asks the person "
                                     "for permission and tells you whether they gave it: call it directly, without "
                                     "asking them yourself first.")},
                     {QStringLiteral("parameters"),
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                  {QStringLiteral("properties"),
                                   QJsonObject{{QStringLiteral("path"),
                                                text(QStringLiteral("Full path of the new file. Its extension is the "
                                                                    "format: .txt, .md, .docx (Word), .xlsx (Excel), .pdf, or the one "
                                                                    "of a code or data file (.cpp, .py, .html, "
                                                                    ".csv)."))},
                                               {QStringLiteral("content"),
                                                text(QStringLiteral("The whole document, written in Markdown; for a code "
                                                                    "or data file, its exact text."))},
                                               {QStringLiteral("title"),
                                                text(QStringLiteral("Optional title of the document."))}}},
                                  {QStringLiteral("required"),
                                   QJsonArray{QStringLiteral("path"), QStringLiteral("content")}}}}}}}};
}

QString FileWriter::instructions() const {
    return QStringLiteral(
        "You can create a document on this computer with create_file: give the full path, with the extension "
        "of the format (.txt, .md, .docx, .xlsx or .pdf; .txt if the person does not say), and the whole text in "
        "content. For an Excel (.xlsx), content is one Markdown table per sheet, under a heading with its name, all the sheets in the same call: the "
        "header is row 1 of the sheet, numbers are plain (1234.5), dates 2026-03-31, and everything that is calculated is a "
        "formula in English with commas (=SUM(B3:B6), =B2-B7), never a number you worked out: count the rows, so that each "
        "one uses the cells it should. Code and data files keep their real extension (.cpp, .py, .html, .csv), never .txt, and content "
        "is their exact text. Call it when the person asks you to write, save or leave a file somewhere; to make a note or "
        "a reminder, write what they told you, and ask what it should say only if they did not say. Nothing is "
        "ever overwritten: if the file exists, choose another name. The file is offered under your answer, "
        "where they can open it or download it from the phone.\n");
}

ToolActivity FileWriter::writing() const {
    return {tr("Writing the file…"), QStringLiteral("disk")};
}

ToolActivity FileWriter::preparing(const ToolCall& partial) const {
    const QString name = QFileInfo(QDir::fromNativeSeparators(partial.arguments.value(QLatin1String("path")).toString())).fileName();
    return name.isEmpty() ? writing() : ToolActivity{tr("Writing %1…").arg(name), QStringLiteral("disk")};
}

ToolActivity FileWriter::running(const ToolCall& call) const {
    const QString path = native(call.arguments.value(QLatin1String("path")).toString().trimmed());
    if (!path.isEmpty())
        return {tr("Preparing %1…").arg(path), QStringLiteral("disk")};
    return writing();
}

ToolActivity FileWriter::afterwards() const {
    return {tr("Looking at the result…"), QStringLiteral("disk")};
}

QString FileWriter::unavailable() const {
    return QStringLiteral("Error: files cannot be created in this conversation: the person has not turned that on. "
                          "Give them the text in your answer instead.");
}

bool FileWriter::repeatable(const ToolCall& call) const {
    return !m_refusedContent.isEmpty() && call.arguments.value(QLatin1String("content")).toString() == m_refusedContent;
}

bool FileWriter::prepare(const ToolCall& call, const Work&, ToolPermission* ask, QString* error) {
    const QString path = QDir::cleanPath(QDir::fromNativeSeparators(call.arguments.value(QLatin1String("path")).toString().trimmed()));
    const QString content = call.arguments.value(QLatin1String("content")).toString();
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isAbsolute() || info.fileName().isEmpty()) {
        *error = QStringLiteral("Error: path must be the full path of the new file, with its name.");
        return false;
    }
    const bool code = codeFileName(info.fileName(), QString()) == info.fileName();
    const QString format = code ? QStringLiteral("code") : normalizedDocumentFormat(info.suffix());
    if (format.isEmpty()) {
        *error = QStringLiteral("Error: %1 does not end in a format that can be written: use .txt, .md, .docx, .xlsx or .pdf, "
                                "or the extension of a code or data file.")
                     .arg(native(path));
        return false;
    }
    if (content.trimmed().isEmpty()) {
        *error = QStringLiteral("Error: content is empty. Put the whole text of the document in content.");
        return false;
    }
    if (content.size() > kMaxChars) {
        *error = QStringLiteral("Error: the document has %L1 characters and the limit is %L2. Make it shorter.")
                     .arg(content.size())
                     .arg(kMaxChars);
        return false;
    }
    m_mistakes.clear();
    if (format == QLatin1String("xlsx")) {
        if (describeWorkbook(content, info.completeBaseName()).isEmpty()) {
            *error = QStringLiteral("Error: an Excel needs at least one Markdown table in content: | a | b |, then |---|---|, "
                                    "then its rows. Each table is a sheet, named by the heading above it.");
            return false;
        }
        m_mistakes = workbookMistakes(content, info.completeBaseName());
        // A la tercera, o si insiste con lo mismo, se crea igual, diciéndolo.
        if (!m_mistakes.isEmpty() && !repeatable(call) && ++m_refused < 3) {
            m_refusedContent = content;
            *error = QStringLiteral("Error: the Excel was not created, because some formulas are wrong:\n%1\nCorrect them, check "
                                    "the other formulas against those rows and columns too, and call it again with the whole "
                                    "content. Do not answer the person before that: the file does not exist.").arg(m_mistakes);
            return false;
        }
    }
    if (QFileInfo::exists(path) || info.isSymLink()) {
        *error = QStringLiteral("Error: %1 already exists, and nothing is overwritten. Choose another name.").arg(native(path));
        return false;
    }
    if (TrashTool::landsInSystem(path)) {
        *error = QStringLiteral("Error: %1 is inside the operating system's folders; nothing is created there.").arg(native(path));
        return false;
    }
    m_path = path;
    m_format = format;
    m_title = call.arguments.value(QLatin1String("title")).toString().trimmed();
    m_content = code ? codeText(content) : content;
    const bool folder = QFileInfo(info.absolutePath()).isDir();
    ask->items.append(QVariantMap{{QStringLiteral("path"), native(path)}, {QStringLiteral("size"), QString()},
                                  {QStringLiteral("folder"), false}, {QStringLiteral("files"), 0}});
    ask->title = tr("Create this file?");
    ask->text = (folder ? tr("The agent wants to create this %1 document with what it wrote.")
                        : tr("The agent wants to create this %1 document with what it wrote, and its folder."))
                    .arg(code ? info.suffix().isEmpty() ? tr("text") : info.suffix().toUpper() : format.toUpper());
    // Nunca pisa nada: se puede aceptar solo, menos lo que se ejecutaría (un
    // .bat en la carpeta de inicio).
    ask->safe = !FilePreview::runnable(path);
    ask->accept = tr("Create it");
    ask->decline = tr("Do not create it");
    return true;
}

QString FileWriter::perform(const ToolCall&, const Work&, bool* failed) {
    const QFileInfo info(m_path);
    if (!QDir().mkpath(info.absolutePath())) {
        *failed = true;
        return QStringLiteral("Error: nothing was created: the folder %1 could not be created.").arg(native(info.absolutePath()));
    }
    // Se escribe al lado con otro nombre y luego se le pone el suyo: renombrar
    // no pisa nada, así que si mientras tanto apareció uno igual, se queda.
    const QString partial = info.absolutePath() + QStringLiteral("/.%1.hex-partial").arg(info.fileName());
    QFile::remove(partial);
    const QString why = writeDocument(m_format, m_title, m_content, partial);
    if (!why.isEmpty()) {
        QFile::remove(partial);
        *failed = true;
        return QStringLiteral("Error: %1 could not be written: %2").arg(native(m_path), why);
    }
    if (!QFile::rename(partial, m_path)) {
        QFile::remove(partial);
        *failed = true;
        return QFileInfo::exists(m_path)
                   ? QStringLiteral("Error: %1 appeared meanwhile, and nothing is overwritten. Choose another name.").arg(native(m_path))
                   : QStringLiteral("Error: %1 could not be written.").arg(native(m_path));
    }
    return QStringLiteral("Created %1 (%2, %3). It is offered under your answer, where the person can open it or "
                          "download it from the phone.")
        .arg(native(m_path), m_format == QLatin1String("code") ? QStringLiteral("code") : m_format.toUpper(), sizeText(QFileInfo(m_path).size())) +
           (m_mistakes.isEmpty() ? QString() : QStringLiteral("\nBut these formulas are still wrong:\n%1\nTell the person which "
                                                                    "cells they have to check.").arg(m_mistakes));
}

// Su ficha, como la de `show_file`: un fichero de este equipo.
void FileWriter::performed(const ToolCall&, ToolResult* result) {
    if (result->failed)
        return;
    const QFileInfo info(m_path);
    result->extra.insert(QStringLiteral("desk"), QJsonArray{m_path});   // y a la mesa, para seguir con él
    result->extra.insert(QStringLiteral("file"),
                         QJsonObject{{QStringLiteral("name"), info.fileName()},
                                     {QStringLiteral("url"), QUrl::fromLocalFile(m_path).toString()},
                                     {QStringLiteral("size"), double(info.size())}});
}

}
