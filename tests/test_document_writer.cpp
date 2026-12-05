#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPdfDocument>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/document_writer.hpp"

using namespace hexcore;

namespace {

const QString kSample = QStringLiteral(
    "# Informe de prueba\n\n"
    "Un párrafo con **negrita**, *cursiva*, `código` y un [enlace](https://example.org/a?b=1&c=2).\n\n"
    "## Lista\n\n"
    "- uno\n"
    "- dos\n"
    "  - dos y medio\n\n"
    "1. primero\n"
    "2. segundo\n\n"
    "| Producto | Precio |\n"
    "|---|---|\n"
    "| Pan | 1,20 € |\n"
    "| Leche <entera> | 0,95 € |\n\n"
    "```python\n"
    "def hola():\n"
    "    return \"hola\"\n"
    "```\n\n"
    "> Una cita.\n");

// Lo que hay dentro de un zip sin comprimir, por nombre.
QHash<QString, QByteArray> unzip(const QByteArray& zip) {
    QHash<QString, QByteArray> files;
    qsizetype at = 0;
    const auto u16 = [&](qsizetype i) { return quint16(quint8(zip[i]) | (quint8(zip[i + 1]) << 8)); };
    const auto u32 = [&](qsizetype i) { return quint32(u16(i)) | (quint32(u16(i + 2)) << 16); };
    while (at + 30 <= zip.size() && u32(at) == 0x04034b50) {
        const quint32 size = u32(at + 18);
        const quint16 nameLength = u16(at + 26);
        const quint16 extra = u16(at + 28);
        const QString name = QString::fromUtf8(zip.mid(at + 30, nameLength));
        files.insert(name, zip.mid(at + 30 + nameLength + extra, size));
        at += 30 + nameLength + extra + size;
    }
    return files;
}

}

class DocumentWriterTest : public QObject {
    Q_OBJECT
private slots:
    void losFormatos() {
        QCOMPARE(normalizedDocumentFormat(" PDF "), QStringLiteral("pdf"));
        QCOMPARE(normalizedDocumentFormat("word"), QStringLiteral("docx"));
        QCOMPARE(normalizedDocumentFormat(".docx"), QStringLiteral("docx"));
        QCOMPARE(normalizedDocumentFormat("texto"), QStringLiteral("txt"));
        QCOMPARE(normalizedDocumentFormat("markdown"), QStringLiteral("md"));
        QCOMPARE(normalizedDocumentFormat("xlsx"), QString());
    }

    void elNombreDelFichero() {
        QCOMPARE(documentFileName("Informe: ventas/2026?", "pdf"), QStringLiteral("Informe ventas 2026.pdf"));
        QCOMPARE(documentFileName("carta.docx", "docx"), QStringLiteral("carta.docx"));
        QCOMPARE(documentFileName("notas.txt", "md"), QStringLiteral("notas.md"));
        QCOMPARE(documentFileName("  ...  ", "txt"), QStringLiteral("document.txt"));
    }

    void loQueLleva() {
        const QString summary = describeDocument(kSample);
        QVERIFY2(summary.contains("headings: Informe de prueba / Lista"), qPrintable(summary));
        QVERIFY2(summary.contains("1 table"), qPrintable(summary));
        QVERIFY2(summary.contains("5 list items"), qPrintable(summary));
        QVERIFY2(summary.contains("1 code block"), qPrintable(summary));
    }

    void unPdf() {
        QTemporaryDir dir;
        const QString path = dir.filePath("informe.pdf");
        QCOMPARE(writeDocument("pdf", "Informe", kSample, path), QString());
        QPdfDocument pdf;
        QCOMPARE(pdf.load(path), QPdfDocument::Error::None);
        QVERIFY(pdf.pageCount() >= 1);
        QString text;
        for (int i = 0; i < pdf.pageCount(); ++i)
            text += pdf.getAllText(i).text();
        QVERIFY2(text.contains("Informe de prueba"), qPrintable(text));
        QVERIFY(text.contains("negrita"));
        QVERIFY(text.contains("Leche <entera>"));
        QVERIFY(text.contains("return"));
        QCOMPARE(pdf.metaData(QPdfDocument::MetaDataField::Title).toString(), QStringLiteral("Informe"));
    }

    void unWord() {
        QTemporaryDir dir;
        const QString path = dir.filePath("informe.docx");
        QCOMPARE(writeDocument("docx", "Informe & co", kSample, path), QString());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QHash<QString, QByteArray> parts = unzip(file.readAll());
        QVERIFY(parts.contains("[Content_Types].xml"));
        QVERIFY(parts.contains("word/styles.xml"));
        QVERIFY(parts.contains("word/numbering.xml"));
        const QString body = QString::fromUtf8(parts.value("word/document.xml"));
        QVERIFY(body.contains("<w:pStyle w:val=\"Heading1\"/>"));
        QVERIFY(body.contains(">Informe de prueba</w:t>"));
        QVERIFY(body.contains("<w:b/>"));
        QVERIFY(body.contains("<w:i/>"));
        QVERIFY(body.contains("Leche &lt;entera&gt;"));
        QVERIFY(body.contains("<w:tbl>"));
        QVERIFY(body.contains("<w:numId w:val=\"1\"/>"));
        // La lista numerada es otra: empieza en su 1.
        QVERIFY(body.contains("<w:numId w:val=\"2\"/>") || body.contains("<w:numId w:val=\"3\"/>"));
        QVERIFY(body.contains("<w:pStyle w:val=\"Code\"/>"));
        QVERIFY(body.contains("<w:pStyle w:val=\"Quote\"/>"));
        QVERIFY(body.contains("<w:hyperlink r:id=\"rId100\""));
        const QString relations = QString::fromUtf8(parts.value("word/_rels/document.xml.rels"));
        QVERIFY(relations.contains("Target=\"https://example.org/a?b=1&amp;c=2\""));
        QVERIFY(QString::fromUtf8(parts.value("docProps/core.xml")).contains("<dc:title>Informe &amp; co</dc:title>"));
    }

    void unTexto() {
        QTemporaryDir dir;
        const QString path = dir.filePath("informe.txt");
        QCOMPARE(writeDocument("txt", "Informe", kSample, path), QString());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(file.readAll());
        QVERIFY2(text.startsWith("Informe de prueba\n=================\n"), qPrintable(text));
        QVERIFY(text.contains("negrita"));
        QVERIFY(!text.contains("**"));
        QVERIFY(text.contains("enlace (https://example.org/a?b=1&c=2)"));
        QVERIFY(text.contains("- uno\n- dos\n   - dos y medio"));
        QVERIFY(text.contains("1. primero\n2. segundo"));
        QVERIFY(text.contains("Pan | 1,20 €"));
        QVERIFY(text.contains("    def hola():"));
        QVERIFY(text.contains("> Una cita."));
    }

    void unMarkdown() {
        QTemporaryDir dir;
        const QString path = dir.filePath("informe.md");
        QCOMPARE(writeDocument("md", "Informe", kSample, path), QString());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()), kSample);
    }

    void unSitioQueNoSePuede() {
        QTemporaryDir dir;
        QVERIFY(!writeDocument("pdf", "x", kSample, dir.filePath("no/existe/x.pdf")).isEmpty());
        QVERIFY(!writeDocument("docx", "x", kSample, dir.filePath("no/existe/x.docx")).isEmpty());
        QVERIFY(!writeDocument("xlsx", "x", kSample, dir.filePath("x.xlsx")).isEmpty());
    }

    // Para mirarlos a mano: HEXCORE_DOCUMENTS=<carpeta> deja allí los cuatro.
    void paraMirarlos() {
        const QString folder = qEnvironmentVariable("HEXCORE_DOCUMENTS");
        if (folder.isEmpty())
            QSKIP("HEXCORE_DOCUMENTS no está puesto");
        for (const QString& format : documentFormats())
            QCOMPARE(writeDocument(format, "Informe", kSample, QDir(folder).filePath("informe." + format)), QString());
    }
};

QTEST_MAIN(DocumentWriterTest)
#include "test_document_writer.moc"
