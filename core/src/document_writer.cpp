#include "hexcore/document_writer.hpp"

#include "document_content.hpp"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

namespace hexcore {

using detail::readDocument;
using detail::toDocx;
using detail::toPlainText;
using detail::writePdf;

QStringList documentFormats() {
    return {QStringLiteral("pdf"), QStringLiteral("docx"), QStringLiteral("txt"), QStringLiteral("md")};
}

QString normalizedDocumentFormat(const QString& format) {
    QString f = format.trimmed().toLower();
    if (f.startsWith(QLatin1Char('.')))
        f.remove(0, 1);
    if (f == QLatin1String("pdf"))
        return QStringLiteral("pdf");
    if (f == QLatin1String("docx") || f == QLatin1String("doc") || f == QLatin1String("word"))
        return QStringLiteral("docx");
    if (f == QLatin1String("txt") || f == QLatin1String("text") || f == QLatin1String("texto") ||
        f == QLatin1String("plain") || f == QLatin1String("plaintext"))
        return QStringLiteral("txt");
    if (f == QLatin1String("md") || f == QLatin1String("markdown"))
        return QStringLiteral("md");
    return {};
}

QString documentFileName(const QString& name, const QString& format) {
    QString base = name.trimmed();
    // Si el modelo ya le puso la extensión, fuera: se pone la del formato.
    static const QRegularExpression extension(QStringLiteral("\\.(pdf|docx?|txt|md|markdown)$"),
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

QString describeDocument(const QString& markdown) {
    static const QRegularExpression heading(QStringLiteral("^\\s{0,3}(#{1,6})\\s+(.+?)\\s*#*\\s*$"));
    static const QRegularExpression separator(QStringLiteral("^\\s*\\|?\\s*:?-{2,}:?\\s*(\\|\\s*:?-{2,}:?\\s*)*\\|?\\s*$"));
    static const QRegularExpression item(QStringLiteral("^\\s*([-*+]|\\d+[.)])\\s+\\S"));
    static const QRegularExpression fence(QStringLiteral("^\\s*(```|~~~)"));
    QStringList headings;
    int tables = 0, items = 0, codeBlocks = 0;
    bool inCode = false;
    QString prose;
    for (const QString& line : markdown.split(QLatin1Char('\n'))) {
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
        } else if (separator.match(line).hasMatch() && line.contains(QLatin1Char('-'))) {
            ++tables;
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
    const QString kind = normalizedDocumentFormat(format);
    if (kind.isEmpty())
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
    else if (kind == QLatin1String("txt"))
        bytes = toPlainText(readDocument(markdown)).toUtf8();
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
