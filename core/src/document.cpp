#include "hexcore/document.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QPdfDocument>
#include <QStringDecoder>
#include <QTemporaryFile>

#include "office_text.hpp"
#include "zip_reader.hpp"

namespace hexcore {

namespace {
// De un fichero de texto no se lee más que esto.
const qint64 kMaxBytes = 16 * 1024 * 1024;

QString tr(const char* text) {
    return QCoreApplication::translate("hexcore", text);
}

bool fail(QString* error, const QString& why) {
    if (error)
        *error = why;
    return false;
}

// Saltos de línea de un solo tipo y sin espacio sobrante en los extremos.
QString tidy(QString text) {
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text.remove(QChar(0xFEFF));
    return text.trimmed();
}

bool loadPdf(QIODevice& device, Document* document, QString* error) {
    QPdfDocument pdf;
    pdf.load(&device);
    const QPdfDocument::Error status = pdf.error();
    if (status == QPdfDocument::Error::IncorrectPassword)
        return fail(error, tr("The PDF is protected with a password."));
    if (status != QPdfDocument::Error::None || pdf.status() != QPdfDocument::Status::Ready)
        return fail(error, tr("Could not read the PDF."));
    QString text;
    for (int page = 0; page < pdf.pageCount() && text.size() < kDocumentMaxChars; ++page) {
        const QString piece = tidy(pdf.getAllText(page).text());
        if (piece.isEmpty())
            continue;
        if (!text.isEmpty())
            text += QLatin1String("\n\n");
        text += piece;
    }
    if (text.isEmpty())
        return fail(error, tr("The PDF has no text: it may be a scan."));
    document->pages = pdf.pageCount();
    document->text = text.left(kDocumentMaxChars);
    return true;
}

// Un ZIP: la lista de lo que lleva. Un Word también empieza así, y no lo es.
bool isZip(const QString& name, const QByteArray& start) {
    return name.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive) && start.startsWith(QByteArray("PK\x03\x04", 4));
}

bool loadZip(const QString& path, Document* document, QString* error) {
    QString why;
    document->text = detail::describeZip(path, &why);
    return !document->text.isEmpty() || fail(error, tr("Could not open the ZIP: %1").arg(why));
}

bool isOffice(const QString& name, const QByteArray& start) {
    return detail::isOfficeName(name) && start.startsWith(QByteArray("PK\x03\x04", 4));
}

bool loadOffice(const QString& path, Document* document, QString* error) {
    QString why;
    document->text = tidy(detail::officeText(path, &why));
    if (!why.isEmpty())
        return fail(error, tr("Could not read the Office document: %1").arg(why));
    return !document->text.isEmpty() || fail(error, tr("The document has no text: it may only have images."));
}

bool loadText(QIODevice& device, Document* document, QString* error) {
    const QByteArray bytes = device.read(kMaxBytes);
    QString text;
    if (detail::isOldOffice(bytes))
        return fail(error, tr("It is an old Office document (.doc, .xls) or it has a password. Save it as .docx or "
                              ".xlsx, without a password."));
    if (const auto encoding = QStringConverter::encodingForData(bytes)) {
        text = QStringDecoder(*encoding).decode(bytes);
    } else {
        // Un fichero con bytes nulos y sin marca de UTF-16 no es texto.
        if (bytes.contains('\0'))
            return fail(error, tr("This file is not a text document."));
        QStringDecoder utf8(QStringConverter::Utf8);
        text = utf8.decode(bytes);
        if (utf8.hasError())
            text = QString::fromLatin1(bytes);
    }
    text = tidy(text);
    if (text.isEmpty())
        return fail(error, tr("The document is empty."));
    document->text = text.left(kDocumentMaxChars);
    return true;
}
}

bool loadDocument(const QString& path, Document* document, QString* error) {
    *document = {};
    document->name = QFileInfo(path).fileName();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, tr("Could not open the document: %1").arg(file.errorString()));
    if (isZip(path, file.peek(4)))
        return loadZip(path, document, error);
    if (isOffice(path, file.peek(4)))
        return loadOffice(path, document, error);
    return file.peek(5) == "%PDF-" ? loadPdf(file, document, error) : loadText(file, document, error);
}

bool loadDocumentData(const QString& name, const QByteArray& bytes, Document* document, QString* error) {
    *document = {};
    document->name = name;
    if (isZip(name, bytes) || isOffice(name, bytes)) {
        QTemporaryFile file;
        if (!file.open() || file.write(bytes) != bytes.size() || !file.flush())
            return fail(error, tr("Could not open the document: %1").arg(file.errorString()));
        return isZip(name, bytes) ? loadZip(file.fileName(), document, error)
                                  : loadOffice(file.fileName(), document, error);
    }
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    return bytes.startsWith("%PDF-") ? loadPdf(buffer, document, error) : loadText(buffer, document, error);
}

}
