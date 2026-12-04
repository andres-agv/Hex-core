#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/document.hpp"
#include "pdf_fixture.hpp"

using hexcore::Document;
using hexcore::loadDocument;

class DocumentTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    QString write(const QString& name, const QByteArray& bytes) {
        const QString path = m_dir.filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
            return {};
        return path;
    }

private slots:
    void textoEnUtf8() {
        Document doc;
        QString error;
        QVERIFY2(loadDocument(write("notas.md", "# Título\r\n\r\nUna línea con eñe.\r\n"), &doc, &error),
                 qPrintable(error));
        QCOMPARE(doc.name, QStringLiteral("notas.md"));
        QCOMPARE(doc.text, QStringLiteral("# Título\n\nUna línea con eñe."));
        QCOMPARE(doc.pages, 0);
    }

    // Un fichero antiguo en Latin-1 no es UTF-8 válido: se lee como Latin-1.
    void textoEnLatin1() {
        Document doc;
        QVERIFY(loadDocument(write("viejo.txt", QByteArray("a\xF1o")), &doc));
        QCOMPARE(doc.text, QStringLiteral("año"));
    }

    void textoEnUtf16ConMarca() {
        const QString text = QStringLiteral("señal");
        QByteArray bytes("\xFF\xFE", 2);
        bytes.append(reinterpret_cast<const char*>(text.utf16()), text.size() * 2);
        Document doc;
        QVERIFY(loadDocument(write("ancho.txt", bytes), &doc));
        QCOMPARE(doc.text, text);
    }

    void unBinarioNoEsUnDocumento() {
        Document doc;
        QString error;
        QVERIFY(!loadDocument(write("programa.bin", QByteArray("MZ\0\0\x03\0", 6)), &doc, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(doc.name, QStringLiteral("programa.bin"));
    }

    void vacioONoExiste() {
        Document doc;
        QString error;
        QVERIFY(!loadDocument(write("vacio.txt", "  \n "), &doc, &error));
        QVERIFY(!error.isEmpty());
        error.clear();
        QVERIFY(!loadDocument(m_dir.filePath("no-existe.txt"), &doc, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(doc.name, QStringLiteral("no-existe.txt"));
    }

    // El texto de un PDF, página a página y en orden.
    void pdfConTexto() {
        Document doc;
        QString error;
        QVERIFY2(loadDocument(write("informe.pdf", pdfWithPages({"Primera pagina", "Segunda pagina"})), &doc, &error),
                 qPrintable(error));
        QCOMPARE(doc.pages, 2);
        QCOMPARE(doc.text, QStringLiteral("Primera pagina\n\nSegunda pagina"));
    }

    // Lo que decide es el contenido, no la extensión.
    void pdfConOtraExtension() {
        Document doc;
        QVERIFY(loadDocument(write("informe.dat", pdfWithPages({"Hola"})), &doc));
        QCOMPARE(doc.text, QStringLiteral("Hola"));
    }

    // Un PDF escaneado no trae texto: se dice, no se envía vacío.
    void pdfSinTexto() {
        Document doc;
        QString error;
        QVERIFY(!loadDocument(write("escaneado.pdf", pdfWithPages({""})), &doc, &error));
        QVERIFY(!error.isEmpty());
    }

    void pdfRoto() {
        Document doc;
        QString error;
        QVERIFY(!loadDocument(write("roto.pdf", "%PDF-1.4\nesto no es un pdf"), &doc, &error));
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(DocumentTest)
#include "test_document.moc"
