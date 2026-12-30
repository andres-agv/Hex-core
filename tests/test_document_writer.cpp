#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPdfDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include "hexcore/document_writer.hpp"
#include "hexcore/file_preview.hpp"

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

// Dos como los que dio un modelo de verdad (2026-12-29). Un texto ya maquetado
// con sus saltos y su sangría, con rayas entre apartados y cuatro tablas…
const QString kPlan = QStringLiteral(
    "        PLAN DE LA SEMANA\n"
    "Zona: Norte\n"
    "Fecha: 12/01/2027\n"
    "\n"
    "---\n"
    "\n"
    "Lunes      09:00   Almacén\n"
    "Martes     10:30   Oficina\n"
    "   (llevar mi_fichero_1 y C:\\datos\\_viejo; 5*3*2 cajas)\n"
    "\n"
    "---\n"
    "\n"
    "| Material | Unidades | Precio |\n"
    "|---|:---:|---:|\n"
    "| **Tubo** de cobre | 4 | 12,50 € |\n"
    "| Codo | 120 | 0,95 € |\n"
    "Total sin IVA\n"
    "\n"
    "---\n"
    "\n"
    "| a | b |\n|---|---|\n| 1 | 2 |\n"
    "\n---\n\n"
    "| a | b |\n|---|---|\n| 1 | 2 |\n"
    "\n---\n\n"
    "| a | b |\n|---|---|\n| 1 | 2 |\n"
    "\n"
    "Firma: ________    Fecha: ________\n");
// …y uno con Markdown, con los datos en líneas seguidas.
const QString kVisit = QStringLiteral(
    "# Parte de visita\n\n"
    "**Zona:** Norte\n"
    "**Fecha:** 12/01/2027\n"
    "Ver https://example.org/a\n"
    "y firmar\n\n"
    "- Revisar la caldera\n"
    "  y el depósito\n"
    "- Cerrar\n\n"
    "Gastos:\n"
    "| Concepto | Importe |\n"
    "|:---|---:|\n"
    "| Desplazamiento hasta el almacén del polígono, ida y vuelta, con peaje | 35 € |\n"
    "| Comida | 12 € |\n");

QByteArray written(const QString& format, const QString& text) {
    QTemporaryDir dir;
    const QString path = dir.filePath("x." + format);
    if (!writeDocument(format, "x", text, path).isEmpty())
        return {};
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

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
    // Los de código y datos, con su extensión y no con .txt.
    void losDeCodigo_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("format");
        QTest::addColumn<QString>("file");
        QTest::newRow("code") << "main.cpp" << "code" << "main.cpp";
        QTest::newRow("dice txt") << "main.cpp" << "txt" << "main.cpp";
        QTest::newRow("con el txt detrás") << "main.cpp.txt" << "txt" << "main.cpp";
        QTest::newRow("la dice el formato") << "juego" << "cpp" << "juego.cpp";
        QTest::newRow("el lenguaje") << "juego" << "Python" << "juego.py";
        QTest::newRow("con punto") << "datos" << ".csv" << "datos.csv";
        QTest::newRow("sin formato") << "index.html" << "" << "index.html";
        QTest::newRow("cmake") << "CMakeLists.txt" << "txt" << "CMakeLists.txt";
        QTest::newRow("sin extensión") << "Makefile" << "code" << "Makefile";
        QTest::newRow("con punto delante") << ".gitignore" << "code" << ".gitignore";
        QTest::newRow("con carpeta") << "src\\ui/ventana.qml" << "code" << "ventana.qml";
        QTest::newRow("un pdf") << "main.cpp" << "pdf" << "";
        QTest::newRow("texto") << "notas.txt" << "txt" << "";
        QTest::newRow("markdown") << "README.md" << "md" << "";
        QTest::newRow("excel") << "Lista" << "xlsx" << "";
        QTest::newRow("excel con nombre") << "Lista.xlsx" << "code" << "";
        QTest::newRow("un programa") << "juego.exe" << "code" << "";
        QTest::newRow("sin decir cuál") << "juego" << "code" << "";
    }
    void losDeCodigo() {
        QFETCH(QString, name);
        QFETCH(QString, format);
        QTEST(codeFileName(name, format), "file");
    }

    void elCodigoVaTalCual() {
        QCOMPARE(codeText("```cpp\nint a;\n\n# b\n```\n"), QStringLiteral("int a;\n\n# b"));
        QCOMPARE(codeText("  int a;\n"), QStringLiteral("  int a;\n"));
        const QString several = QStringLiteral("```cpp\na\n```\ny\n```cpp\nb\n```");
        QCOMPARE(codeText(several), several);
        QTemporaryDir dir;
        const QString code = QStringLiteral("# un comentario\n*p = a * b * c;\n");
        QCOMPARE(writeDocument("code", "x", code, dir.filePath("x.py")), QString());
        QFile file(dir.filePath("x.py"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()), code);
        // Todo lo que se puede escribir se sabe enseñar, para no abrirlo con el equipo.
        for (const char* name : {"a.cpp", "a.bat", "a.vbs", "a.reg", "a.csv", "a.vue", "a.html", "a.asm", ".env", "Makefile", "LICENSE"}) {
            QCOMPARE(writeDocument("code", "x", "hola", dir.filePath(name)), QString());
            QVERIFY2(FilePreview::kind(dir.filePath(name)) != QLatin1String("none"), name);
        }
        QVERIFY(FilePreview::runnable("C:/x/a.BAT"));
        QVERIFY(!FilePreview::runnable("C:/x/a.cpp"));
    }

    void losFormatos() {
        QCOMPARE(normalizedDocumentFormat(" PDF "), QStringLiteral("pdf"));
        QCOMPARE(normalizedDocumentFormat("word"), QStringLiteral("docx"));
        QCOMPARE(normalizedDocumentFormat(".docx"), QStringLiteral("docx"));
        QCOMPARE(normalizedDocumentFormat("texto"), QStringLiteral("txt"));
        QCOMPARE(normalizedDocumentFormat("markdown"), QStringLiteral("md"));
        QCOMPARE(normalizedDocumentFormat("Excel"), QStringLiteral("xlsx"));
        QCOMPARE(normalizedDocumentFormat("pptx"), QString());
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
        // Una raya entre apartados no es una tabla.
        QVERIFY2(describeDocument(kPlan).contains("; 4 tables"), qPrintable(describeDocument(kPlan)));
        QVERIFY(!describeDocument("Hola\n\n---\n\nadiós").contains("table"));
        QVERIFY(describeDocument("> | a | b |\n> |---|---|\n> | 1 | 2 |").contains("1 table"));
        QVERIFY(!describeDocument("```\n| a | b |\n|---|---|\n```").contains("table"));
    }

    // Los saltos y los espacios, como los escribió; solo cambian las tablas.
    void elTextoConservaSusLineas() {
        QString expected = kPlan;
        expected.replace("| Material | Unidades | Precio |\n|---|:---:|---:|\n| **Tubo** de cobre | 4 | 12,50 € |\n| Codo | 120 | 0,95 € |\n",
                         "Material      | Unidades |  Precio\n"
                         "--------------+----------+--------\n"
                         "Tubo de cobre |    4     | 12,50 €\n"
                         "Codo          |   120    |  0,95 €\n");
        expected.replace("| a | b |\n|---|---|\n| 1 | 2 |\n", "a | b\n--+--\n1 | 2\n");
        QCOMPARE(QString::fromUtf8(written("txt", kPlan)), expected);

        const QString plain = QStringLiteral("Uno\n  dos\n\n\n* tres\n1) cuatro   cinco\n=====\n\\\\nas\\_x\n");
        QCOMPARE(QString::fromUtf8(written("txt", plain)), plain);
        QCOMPARE(QString::fromUtf8(written("txt", "```text\n a  b\n**c**\n```")), QStringLiteral(" a  b\n**c**\n"));

        const QString visit = QString::fromUtf8(written("txt", kVisit));
        QVERIFY2(visit.startsWith("Parte de visita\n===============\n\nZona: Norte\nFecha: 12/01/2027\nVer https://example.org/a\ny firmar\n"),
                 qPrintable(visit));
        QVERIFY2(visit.contains("- Revisar la caldera\n  y el depósito\n- Cerrar\n"), qPrintable(visit));
    }

    void elWordConservaLosSaltos() {
        const QString body = QString::fromUtf8(unzip(written("docx", kVisit)).value("word/document.xml"));
        // Un salto dentro del mismo párrafo, y no otro párrafo ni otra viñeta.
        QVERIFY2(body.contains("Norte</w:t><w:br/>"), qPrintable(body));
        QVERIFY(body.contains("12/01/2027</w:t><w:br/><w:t xml:space=\"preserve\">Ver "));
        QVERIFY(body.contains("<w:br/><w:t xml:space=\"preserve\">y firmar</w:t></w:r></w:p>"));
        QVERIFY(body.contains("Revisar la caldera</w:t><w:br/><w:t xml:space=\"preserve\">y el depósito</w:t></w:r></w:p>"));
        QCOMPARE(body.count("<w:numPr>"), 2);
        QVERIFY(!body.contains(QChar(0x205F)));
        // La tabla, aunque vaya pegada al texto de antes; el importe, a la derecha.
        QCOMPARE(body.count("<w:tbl>"), 1);
        QCOMPARE(body.count("<w:jc w:val=\"right\"/>"), 3);
        static const QRegularExpression column("<w:gridCol w:w=\"(\\d+)\"/>");
        QList<int> widths;
        for (const auto& match : column.globalMatch(body))
            widths.append(match.captured(1).toInt());
        QCOMPARE(widths.size(), 2);
        QCOMPARE(widths[0] + widths[1], 9026);
        QVERIFY2(widths[0] > 3 * widths[1], qPrintable(QString::number(widths[1])));
        QVERIFY(widths[1] > 900);
        // Un salto de los de Markdown («  » al final) queda igual.
        QVERIFY(QString::fromUtf8(unzip(written("docx", "- uno  \n  dos\\\n  tres")).value("word/document.xml"))
                    .contains("uno</w:t><w:br/><w:t xml:space=\"preserve\">dos</w:t><w:br/><w:t xml:space=\"preserve\">tres</w:t>"));
        // El código no cambia.
        const QString code = QString::fromUtf8(unzip(written("docx", kSample)).value("word/document.xml"));
        QCOMPARE(code.count("<w:pStyle w:val=\"Code\"/>"), 2);
    }

    void elPdfConservaLosSaltos() {
        QTemporaryDir dir;
        const QString path = dir.filePath("x.pdf");
        QCOMPARE(writeDocument("pdf", "x", kVisit, path), QString());
        QPdfDocument pdf;
        QCOMPARE(pdf.load(path), QPdfDocument::Error::None);
        const QString text = pdf.getAllText(0).text().replace("\r\n", "\n");
        QVERIFY2(text.contains("Zona: Norte\nFecha: 12/01/2027\nVer "), qPrintable(text));
        QVERIFY(text.contains("example.org/a\ny firmar"));
        QVERIFY(!text.contains("|"));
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
        QVERIFY(text.contains("- uno\n- dos\n  - dos y medio"));
        QVERIFY(text.contains("1. primero\n2. segundo"));
        QVERIFY(text.contains("Pan            | 1,20 €\nLeche <entera> | 0,95 €"));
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
        QVERIFY(!writeDocument("pptx", "x", kSample, dir.filePath("x.pptx")).isEmpty());
    }

    // Para mirarlos a mano: HEXCORE_DOCUMENTS=<carpeta> los deja allí en los cuatro formatos.
    void paraMirarlos() {
        const QString folder = qEnvironmentVariable("HEXCORE_DOCUMENTS");
        if (folder.isEmpty())
            QSKIP("HEXCORE_DOCUMENTS no está puesto");
        for (const QString& format : documentFormats())
            QCOMPARE(writeDocument(format, "Informe", kSample, QDir(folder).filePath("informe." + format)), QString());
        for (const QString& format : documentFormats()) {
            QCOMPARE(writeDocument(format, "Plan", kPlan, QDir(folder).filePath("plan." + format)), QString());
            QCOMPARE(writeDocument(format, "Parte", kVisit, QDir(folder).filePath("parte." + format)), QString());
        }
    }
};

QTEST_MAIN(DocumentWriterTest)
#include "test_document_writer.moc"
