#include "hexcore/document_writer.hpp"

#include "document_content.hpp"
#include "hexcore/file_preview.hpp"
#include "zip_tool.hpp"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

namespace hexcore {

using detail::plainText;
using detail::readDocument;
using detail::toDocx;
using detail::toXlsx;
using detail::writePdf;

QStringList documentFormats() {
    return {QStringLiteral("pdf"), QStringLiteral("docx"), QStringLiteral("xlsx"), QStringLiteral("txt"), QStringLiteral("md")};
}

QString normalizedDocumentFormat(const QString& format) {
    QString f = format.trimmed().toLower();
    if (f.startsWith(QLatin1Char('.')))
        f.remove(0, 1);
    if (f == QLatin1String("pdf"))
        return QStringLiteral("pdf");
    if (f == QLatin1String("docx") || f == QLatin1String("doc") || f == QLatin1String("word"))
        return QStringLiteral("docx");
    if (f == QLatin1String("xlsx") || f == QLatin1String("xls") || f == QLatin1String("excel"))
        return QStringLiteral("xlsx");
    if (f == QLatin1String("txt") || f == QLatin1String("text") || f == QLatin1String("texto") ||
        f == QLatin1String("plain") || f == QLatin1String("plaintext"))
        return QStringLiteral("txt");
    if (f == QLatin1String("md") || f == QLatin1String("markdown"))
        return QStringLiteral("md");
    return {};
}

bool isLaidOut(const QString& format) {
    return format == QLatin1String("pdf") || format == QLatin1String("docx") || format == QLatin1String("xlsx");
}

QString documentFileName(const QString& name, const QString& format) {
    QString base = name.trimmed();
    // Si el modelo ya le puso la extensión, fuera: se pone la del formato.
    static const QRegularExpression extension(QStringLiteral("\\.(pdf|docx?|xlsx?|txt|md|markdown)$"),
                                              QRegularExpression::CaseInsensitiveOption);
    base.remove(extension);
    static const QRegularExpression forbidden(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    base.replace(forbidden, QStringLiteral(" "));
    base = base.simplified();
    while (base.endsWith(QLatin1Char('.')) || base.endsWith(QLatin1Char(' ')))
        base.chop(1);
    if (base.size() > 80)
        base = base.left(80).trimmed();
    if (base.isEmpty())
        base = QStringLiteral("document");
    return base + QLatin1Char('.') + format;
}

QString codeFileName(const QString& name, const QString& format) {
    const QString asked = format.trimmed().toLower().remove(QRegularExpression(QStringLiteral("^\\.")));
    const QString kind = normalizedDocumentFormat(asked);
    if (isLaidOut(kind))
        return {};
    static const QRegularExpression forbidden(QStringLiteral("[:*?\"<>|\\x00-\\x1f]"));
    QString file = QFileInfo(QString(name).replace(QLatin1Char('\\'), QLatin1Char('/'))).fileName();
    file = file.replace(forbidden, QStringLiteral(" ")).simplified();
    while (file.endsWith(QLatin1Char('.')))
        file.chop(1);
    // «main.cpp.txt», de cuando solo sabía hacer .txt; «CMakeLists.txt» se llama así.
    static const QStringList prose{QStringLiteral("txt"), QStringLiteral("text"), QStringLiteral("md"), QStringLiteral("markdown")};
    static const QStringList named{QStringLiteral("cmakelists.txt"), QStringLiteral("requirements.txt"),
                                   QStringLiteral("robots.txt"), QStringLiteral("llms.txt")};
    const auto own = [&](const QString& candidate) {
        return named.contains(candidate.toLower()) ||
               (FilePreview::isText(candidate) && !prose.contains(QFileInfo(candidate).suffix().toLower()));
    };
    const QString bare = QFileInfo(file).completeBaseName();
    if (!own(file) && prose.contains(QFileInfo(file).suffix().toLower()) && bare.contains(QLatin1Char('.')) && own(bare))
        file = bare;
    if (file.size() > 100)
        return {};
    if (own(file))
        return file;
    // La extensión la dice el formato: «cpp», «.csv», «python».
    if (!kind.isEmpty() || asked.isEmpty() || file.isEmpty())
        return {};
    const QString known = FilePreview::suffixFor(asked);
    const QString suffix = known == QLatin1String("txt") ? asked : known;
    if (suffix == QLatin1String("Dockerfile"))
        return suffix;
    static const QRegularExpression plain(QStringLiteral("^[a-z0-9]{1,12}$"));
    const QString made = file + QLatin1Char('.') + suffix;
    return plain.match(suffix).hasMatch() && own(made) ? made : QString();
}

QString codeText(const QString& content) {
    static const QRegularExpression fence(
        QStringLiteral("^\\s*(`{3,}|~{3,})[^\\n`]*\\n(.*?)\\n?[ \\t]*\\1\\s*$"), QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = fence.match(content);
    // Con otra valla dentro son varios bloques: no es la de fuera.
    if (match.hasMatch() && !match.captured(2).contains(QLatin1Char('\n') + match.captured(1)))
        return match.captured(2);
    return content;
}

QString describeWorkbook(const QString& markdown, const QString& title) {
    const QList<detail::SourceTable> tables = detail::findTables(markdown.split(QLatin1Char('\n')));
    const QStringList names = detail::sheetNames(markdown, title);
    QStringList parts;
    for (qsizetype i = 0; i < qMin(names.size(), tables.size()); ++i)
        parts.append(QStringLiteral("sheet \"%1\" with %2 rows and %3 columns")
                         .arg(names.at(i), QString::number(tables.at(i).rows.size()), QString::number(tables.at(i).columns.size())));
    // Alguno promete tres hojas y hace una.
    return parts.isEmpty() ? QString() : QStringLiteral("%1 in all: %2").arg(parts.size() == 1 ? QStringLiteral("1 sheet")
                                                        : QStringLiteral("%1 sheets").arg(parts.size()), parts.join(QStringLiteral("; ")));
}

QString workbookMistakes(const QString& markdown, const QString& title) {
    return detail::formulaProblems(markdown, title);
}

QString describeDocument(const QString& markdown) {
    static const QRegularExpression heading(QStringLiteral("^\\s{0,3}(#{1,6})\\s+(.+?)\\s*#*\\s*$"));
    static const QRegularExpression item(QStringLiteral("^\\s*([-*+]|\\d+[.)])\\s+\\S"));
    static const QRegularExpression fence(QStringLiteral("^\\s*(```|~~~)"));
    QStringList headings;
    int items = 0, codeBlocks = 0;
    bool inCode = false;
    QString prose;
    const QStringList lines = markdown.split(QLatin1Char('\n'));
    const qsizetype tables = detail::findTables(lines).size();
    for (const QString& line : lines) {
        if (fence.match(line).hasMatch()) {
            if (!inCode)
                ++codeBlocks;
            inCode = !inCode;
            continue;
        }
        if (inCode)
            continue;
        if (const QRegularExpressionMatch m = heading.match(line); m.hasMatch()) {
            if (m.captured(1).size() <= 3 && headings.size() < 12)
                headings.append(m.captured(2).trimmed());
        } else if (item.match(line).hasMatch()) {
            ++items;
        }
        prose += line + QLatin1Char(' ');
    }
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}]+"));
    int words = 0;
    for (auto it = word.globalMatch(prose); it.hasNext(); it.next())
        ++words;
    QStringList parts;
    parts.append(QStringLiteral("about %1 words").arg(words));
    if (!headings.isEmpty())
        parts.append(QStringLiteral("headings: %1").arg(headings.join(QStringLiteral(" / "))));
    if (tables > 0)
        parts.append(QStringLiteral("%1 table%2").arg(tables).arg(tables == 1 ? "" : "s"));
    if (items > 0)
        parts.append(QStringLiteral("%1 list item%2").arg(items).arg(items == 1 ? "" : "s"));
    if (codeBlocks > 0)
        parts.append(QStringLiteral("%1 code block%2").arg(codeBlocks).arg(codeBlocks == 1 ? "" : "s"));
    return parts.join(QStringLiteral("; "));
}

QString writeDocument(const QString& format, const QString& title, const QString& markdown, const QString& path) {
    if (format == QLatin1String("zip"))
        return detail::writeZip(markdown, path);
    const bool code = format == QLatin1String("code");
    const QString kind = normalizedDocumentFormat(format);
    if (kind.isEmpty() && !code)
        return QStringLiteral("unknown format: %1").arg(format);
    if (kind == QLatin1String("pdf")) {
        // QPdfWriter no dice si pudo escribir: se mira antes que se puede.
        QFile probe(path);
        if (!probe.open(QIODevice::WriteOnly))
            return probe.errorString();
        probe.close();
        writePdf(title, markdown, path);
        if (QFileInfo(path).size() == 0)
            return QStringLiteral("the PDF could not be written");
        return {};
    }
    QByteArray bytes;
    if (kind == QLatin1String("docx"))
        bytes = toDocx(readDocument(markdown), title);
    else if (kind == QLatin1String("xlsx")) {
        bytes = toXlsx(markdown, title);
        if (bytes.isEmpty())
            return QStringLiteral("it has no table");
    }
    else if (kind == QLatin1String("txt"))
        bytes = plainText(markdown).toUtf8();
    else
        bytes = (markdown.endsWith(QLatin1Char('\n')) ? markdown : markdown + QLatin1Char('\n')).toUtf8();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    file.write(bytes);
    if (!file.commit())
        return file.errorString();
    return {};
}

}
