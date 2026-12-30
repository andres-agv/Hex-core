// Leer y escribir documentos de Office: el texto de un Word y de un Excel, y los
// Excel que crea el modelo. Los ficheros se hacen aquí a mano, con lo que traen
// los de verdad (estilos, numeración, control de cambios, formatos de número).

#include <QBuffer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "../core/src/office_text.hpp"
#include "../core/src/xlsx_formulas.hpp"
#include "../core/src/xlsx_cells.hpp"
#include "../core/src/zip_writer.hpp"
#include "hexcore/document.hpp"
#include "hexcore/document_writer.hpp"
#include "hexcore/file_tools.hpp"

using namespace hexcore;

namespace {
const QByteArray kXml("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n");
const QByteArray kRel("http://schemas.openxmlformats.org/officeDocument/2006/relationships");
const QByteArray kW("xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"" + kRel +
                    "\" xmlns:mc=\"m\" xmlns:wp=\"wp\" xmlns:pic=\"pic\"");
const QByteArray kS("xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"" + kRel + "\"");

QByteArray rel(const char* id, const char* type, const char* target, const char* more = "") {
    return QByteArray("<Relationship Id=\"") + id + "\" Type=\"" + kRel + "/" + type + "\" Target=\"" + target + "\" " + more + "/>";
}
QByteArray rels(const QByteArray& inside) {
    return kXml + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + inside + "</Relationships>";
}
QByteArray p(const char* text, const char* style = nullptr, const char* more = "") {
    return QByteArray("<w:p><w:pPr>") + (style ? QByteArray("<w:pStyle w:val=\"") + style + "\"/>" : QByteArray()) + more +
           "</w:pPr><w:r><w:t xml:space=\"preserve\">" + text + "</w:t></w:r></w:p>";
}
QByteArray item(const char* text, int level, int list) {
    return p(text, nullptr, qPrintable(QStringLiteral("<w:numPr><w:ilvl w:val=\"%1\"/><w:numId w:val=\"%2\"/></w:numPr>").arg(level).arg(list)));
}
}

class OfficeTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    QString pack(const QString& name, const QList<QPair<QString, QByteArray>>& parts) {
        const QString path = m_dir.filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return {};
        detail::ZipWriter zip(&file);
        for (const auto& [part, bytes] : parts)
            zip.add(part, bytes);
        zip.finish();
        return path;
    }

    QString word(const QString& name, const QByteArray& body, const QByteArray& main = "word/document.xml") {
        return pack(name, {{"[Content_Types].xml", kXml + "<Types/>"},
                           {"_rels/.rels", rels(rel("rId1", "officeDocument", main))},
                           {QString::fromLatin1(main), kXml + "<w:document " + kW + "><w:body>" + body + "<w:sectPr/></w:body></w:document>"},
                           {"word/_rels/" + QString::fromLatin1(main).section('/', -1) + ".rels",
                            rels(rel("rId1", "styles", "styles.xml") + rel("rId2", "numbering", "/word/numbering.xml") +
                                 rel("rId3", "footnotes", "footnotes.xml") +
                                 rel("rId4", "hyperlink", "https://example.org/a", "TargetMode=\"External\""))},
                           {"word/styles.xml",
                            kXml + "<w:styles " + kW + ">"
                            "<w:style w:type=\"paragraph\" w:styleId=\"Ttulo1\"><w:name w:val=\"heading 1\"/></w:style>"
                            "<w:style w:type=\"paragraph\" w:styleId=\"Mio\"><w:name w:val=\"Apartado mio\"/><w:basedOn w:val=\"Ttulo2\"/></w:style>"
                            "<w:style w:type=\"paragraph\" w:styleId=\"Ttulo2\"><w:name w:val=\"heading 2\"/></w:style></w:styles>"},
                           {"word/numbering.xml",
                            kXml + "<w:numbering " + kW + "><w:abstractNum w:abstractNumId=\"0\">"
                            "<w:lvl w:ilvl=\"0\"><w:start w:val=\"1\"/><w:numFmt w:val=\"decimal\"/><w:lvlText w:val=\"%1.\"/></w:lvl>"
                            "<w:lvl w:ilvl=\"1\"><w:start w:val=\"1\"/><w:numFmt w:val=\"decimal\"/><w:lvlText w:val=\"%1.%2\"/></w:lvl>"
                            "<w:lvl w:ilvl=\"2\"><w:start w:val=\"1\"/><w:numFmt w:val=\"lowerLetter\"/><w:lvlText w:val=\"%3)\"/></w:lvl>"
                            "</w:abstractNum><w:abstractNum w:abstractNumId=\"1\"><w:lvl w:ilvl=\"0\"><w:numFmt w:val=\"bullet\"/>"
                            "<w:lvlText w:val=\"\xC2\xB7\"/></w:lvl></w:abstractNum>"
                            "<w:num w:numId=\"5\"><w:abstractNumId w:val=\"0\"/></w:num>"
                            "<w:num w:numId=\"6\"><w:abstractNumId w:val=\"1\"/></w:num>"
                            "<w:num w:numId=\"7\"><w:abstractNumId w:val=\"0\"/><w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"1\"/>"
                            "</w:lvlOverride></w:num></w:numbering>"},
                           {"word/footnotes.xml",
                            kXml + "<w:footnotes " + kW + "><w:footnote w:type=\"separator\" w:id=\"-1\"><w:p/></w:footnote>"
                            "<w:footnote w:id=\"2\">" + p("La nota.") + "</w:footnote></w:footnotes>"}});
    }

    QString book(const QString& name, const QByteArray& rows, const QByteArray& more = {}) {
        return pack(name, {{"_rels/.rels", rels(rel("rId1", "officeDocument", "xl/workbook.xml"))},
                           {"xl/workbook.xml", kXml + "<workbook " + kS + "><workbookPr/><sheets><sheet name=\"Ventas\" sheetId=\"1\" r:id=\"rId1\"/>"
                                               "<sheet name=\"Notas\" sheetId=\"2\" state=\"hidden\" r:id=\"rId2\"/></sheets></workbook>"},
                           {"xl/_rels/workbook.xml.rels", rels(rel("rId1", "worksheet", "worksheets/sheet1.xml") +
                                                               rel("rId2", "worksheet", "worksheets/sheet2.xml") +
                                                               rel("rId3", "styles", "styles.xml") + rel("rId4", "sharedStrings", "sharedStrings.xml"))},
                           {"xl/sharedStrings.xml", kXml + "<sst " + kS + "><si><t>Mes</t></si><si><r><rPr><b/></rPr><t>To</t></r><r><t>tal</t></r>"
                                                    "<rPh sb=\"0\" eb=\"1\"><t>NO</t></rPh></si><si><t>a|b\nc</t></si></sst>"},
                           {"xl/styles.xml", kXml + "<styleSheet " + kS + "><numFmts><numFmt numFmtId=\"170\" formatCode=\"#,##0.00\\ &quot;\xE2\x82\xAC&quot;\"/>"
                                             "<numFmt numFmtId=\"171\" formatCode=\"[$-C0A]d&quot; de &quot;mmmm;@\"/>"
                                             "<numFmt numFmtId=\"172\" formatCode=\"[h]:mm\"/><numFmt numFmtId=\"173\" formatCode=\"0.0&quot; dias&quot;\"/></numFmts>"
                                             "<cellStyleXfs><xf numFmtId=\"14\"/></cellStyleXfs><cellXfs><xf numFmtId=\"0\"/><xf numFmtId=\"14\"/>"
                                             "<xf numFmtId=\"10\"/><xf numFmtId=\"170\"/><xf numFmtId=\"171\"/><xf numFmtId=\"172\"/>"
                                             "<xf numFmtId=\"22\"/><xf numFmtId=\"173\"/><xf numFmtId=\"20\"/></cellXfs></styleSheet>"},
                           {"xl/worksheets/sheet1.xml", kXml + "<worksheet " + kS + "><sheetData>" + rows + "</sheetData></worksheet>"},
                           {"xl/worksheets/sheet2.xml", kXml + "<worksheet " + kS + "><sheetData>" + more + "</sheetData></worksheet>"}});
    }

    static QString read(const QString& path) {
        Document doc;
        QString error;
        return loadDocument(path, &doc, &error) ? doc.text : QStringLiteral("ERROR: ") + error;
    }

private slots:
    void elTextoDeUnWord() {
        const QByteArray table = "<w:tbl><w:tblPr/><w:tblGrid/><w:tr><w:tc><w:p><w:r><w:t>Concepto</w:t></w:r></w:p></w:tc>"
                                 "<w:tc><w:p><w:r><w:t>Precio|IVA</w:t></w:r></w:p></w:tc></w:tr>"
                                 "<w:tr><w:tc><w:tcPr><w:gridSpan w:val=\"2\"/></w:tcPr>" + p("Todo") + p("junto") + "</w:tc></w:tr></w:tbl>";
        const QString path = word("contrato.docx",
            p("Contrato", "Ttulo1") + p("Objeto", "Mio") +
            "<w:p><w:r><w:t>Se paga </w:t></w:r><w:del><w:r><w:delText>nada</w:delText></w:r></w:del><w:ins><w:r><w:t>a 30</w:t></w:r></w:ins>"
            "<w:r><w:t xml:space=\"preserve\"> d\xC3\xAD" "as</w:t><w:footnoteReference w:id=\"2\"/></w:r></w:p>"
            "<w:p><w:r><w:t xml:space=\"preserve\">Ver </w:t></w:r><w:hyperlink r:id=\"rId4\"><w:r><w:t>la web</w:t></w:r></w:hyperlink></w:p>" +
            item("Partes", 0, 5) + item("Una", 1, 5) + item("Otra", 1, 5) + item("detalle", 2, 5) + item("Plazo", 0, 5) + item("Inicio", 1, 5) +
            p("Aparte.") + item("suelto", 0, 6) + item("otro", 0, 6) + p("Otra lista.") + item("De nuevo", 0, 7) + table +
            "<w:p><w:r><mc:AlternateContent><mc:Choice><w:drawing><wp:docPr descr=\"Una firma\"/><pic:pic/></w:drawing></mc:Choice>"
            "<mc:Fallback><w:t>REPETIDO</w:t></mc:Fallback></mc:AlternateContent></w:r></w:p>");
        QCOMPARE(read(path), QStringLiteral(
            "# Contrato\n\n## Objeto\n\nSe paga a 30 días[^2]\n\nVer [la web](https://example.org/a)\n\n"
            "1. Partes\n  1.1 Una\n  1.2 Otra\n    a) detalle\n2. Plazo\n  2.1 Inicio\n\nAparte.\n\n- suelto\n- otro\n\n"
            "Otra lista.\n\n1. De nuevo\n\n| Concepto | Precio\\|IVA |\n|---|---|\n| Todo junto |  |\n\n"
            "[image: Una firma]\n\n[^2]: La nota."));
    }

    // Los de Word en la web llaman de otra forma a la pieza principal.
    void otraPiezaPrincipal() {
        QCOMPARE(read(word("web.docx", p("Hola"), "word/document2.xml")), QStringLiteral("Hola"));
    }

    void elTextoDeUnExcel() {
        const QString path = book("ventas.xlsx",
            "<row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v></c><c r=\"C1\" t=\"s\"><v>1</v></c></row>"
            "<row r=\"3\"><c r=\"A3\" s=\"1\"><v>46112</v></c><c r=\"C3\" s=\"3\"><v>1234.5</v></c><c r=\"D3\" s=\"2\"><v>0.215</v></c></row>"
            "<row r=\"4\"><c r=\"A4\" s=\"4\"><v>46112</v></c><c r=\"C4\"><f>SUM(C2:C3)</f><v>0.30000000000000004</v></c><c r=\"D4\" s=\"5\"><v>1.125</v></c></row>"
            "<row r=\"5\"><c r=\"A5\" t=\"b\"><v>1</v></c><c r=\"C5\" t=\"e\"><v>#DIV/0!</v></c><c r=\"D5\"><f>A1+1</f></c><c r=\"E5\" s=\"3\"/></row>"
            "<row r=\"6\"><c r=\"A6\" t=\"inlineStr\"><is><t>x</t></is></c><c r=\"C6\" s=\"6\"><v>46112.75</v></c><c r=\"D6\" s=\"7\"><v>2.5</v></c></row>"
            "<row r=\"9\"><c r=\"A9\" t=\"s\"><v>2</v></c><c r=\"C9\" s=\"8\"><v>0.5</v></c></row>");
        QCOMPARE(read(path), QStringLiteral(
            "## Ventas\n\n| | A | C | D |\n|---|---|---|---|\n| 1 | Mes | Total |\n| 3 | 2026-03-31 | 1234.5 € | 21.5% |\n"
            "| 4 | 2026-03-31 | 0.3 | 27:00 |\n| 5 | TRUE | #DIV/0! | =A1+1 |\n| 6 | x | 2026-03-31 18:00 | 2.5 |\n| 9 | a\\|b c | 12:00 |\n\n"
            "Formulas: C4 =SUM(C2:C3)\n\n## Notas (hidden sheet)\n\n(empty)"));
    }

    void lasColumnas() {
        QCOMPARE(detail::columnOf("A1"), 0);
        QCOMPARE(detail::columnOf("BC12"), 54);
        QCOMPARE(detail::columnOf("XFD1"), 16383);
        QCOMPARE(detail::columnOf("ZZZZ1"), -1);
        for (const int column : {0, 25, 26, 54, 701, 702, 16383})
            QCOMPARE(detail::columnOf(detail::columnName(column) + "7"), column);
    }

    void losQueNoSePueden() {
        const auto put = [this](const QString& name, const QByteArray& bytes) {
            QFile file(m_dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(bytes) ? file.fileName() : QString();
        };
        // De antes de 2007 o con contraseña: se dice qué hacer.
        QVERIFY(read(put("viejo.doc", QByteArray("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1\0\0", 10))).contains(".docx"));
        QVERIFY(read(put("clave.xlsx", QByteArray("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1\0\0", 10))).contains("password"));
        QVERIFY(read(put("roto.docx", QByteArray("PK\x03\x04 nada", 9))).startsWith("ERROR"));
        QVERIFY(read(word("vacio.docx", "")).startsWith("ERROR"));
        QVERIFY(read(book("vacio.xlsx", "")).startsWith("ERROR"));
        // Uno que se mete en sí mismo sin parar no tumba a Hex.
        const int deep = 20000;
        QVERIFY(!read(word("hondo.docx", p("Principio") + "<w:p>" + QByteArray("<w:x>").repeated(deep) + "<w:t>no</w:t>" +
                                       QByteArray("</w:x>").repeated(deep) + "</w:p>")).contains("no"));
    }

    // Un Word hecho aquí se lee con lo mismo que llevaba.
    void elWordDeVuelta() {
        const QString path = m_dir.filePath("vuelta.docx");
        QCOMPARE(writeDocument("docx", "V", "# Uno\n\nTexto con [enlace](https://example.org/x).\n\n1. a\n2. b\n\n- c\n\n| K | V |\n|---|---|\n| 1 | 2 |\n", path), QString());
        QCOMPARE(read(path), QStringLiteral("# Uno\n\nTexto con [enlace](https://example.org/x).\n\n1. a\n2. b\n- c\n\n| K | V |\n|---|---|\n| 1 | 2 |"));
    }

    void unExcelDeVerdad() {
        const QString markdown = QStringLiteral(
            "# Gastos de marzo\n\nLo que se ha gastado.\n\n## Compras\n\n| Fecha | Qué | Importe | Parte |\n|---|---|--:|---|\n"
            "| 2026-03-02 | **Pan** y leche | 1234.50 | 12,5% |\n| 2026-03-05 | 00123 | 1.234,50 € | 50% |\n"
            "| 5/3/2026 | +34 600 000 000 | $20 | |\n| **Total** | | **=SUMA(C2;C4)** | =SUM(C2:C3 |\n\n"
            "## Resumen: a/b\n\n| Dato | Valor |\n|---|---|\n| Total | =Compras!C5*2 |\n| Mal | =Otra!A1 |\n| Red | =WEBSERVICE(\"http://x\") |\n");
        const QString path = m_dir.filePath("gastos.xlsx");
        QCOMPARE(writeDocument("xlsx", "gastos", markdown, path), QString());
        QCOMPARE(read(path), QStringLiteral(
            "## Compras\n\n| | A | B | C | D |\n|---|---|---|---|---|\n| 1 | Fecha | Qué | Importe | Parte |\n"
            "| 2 | 2026-03-02 | Pan y leche | 1234.5 | 12.5% |\n| 3 | 2026-03-05 | 00123 | 1234.5 € | 50% |\n"
            "| 4 | 5/3/2026 | +34 600 000 000 | 20 $ |\n| 5 | Total | | =SUM(C2,C4) | =SUM(C2:C3 |\n\n"
            "## Resumen a b\n\n| | A | B |\n|---|---|---|\n| 1 | Dato | Valor |\n| 2 | Total | =Compras!C5*2 |\n| 3 | Mal | =Otra!A1 |\n"
            "| 4 | Red | =WEBSERVICE(\"http://x\") |"));
        // Las que no valen son texto y no fórmulas.
        detail::OfficePackage package;
        QString why;
        QVERIFY(package.open(path, &why));
        const QByteArray one = package.part("xl/worksheets/sheet1.xml"), two = package.part("xl/worksheets/sheet2.xml");
        QCOMPARE(one.count("<f>"), 1);
        QCOMPARE(two.count("<f>"), 1);
        QVERIFY(!writeDocument("xlsx", "x", "Sin tabla.", m_dir.filePath("no.xlsx")).isEmpty());
        QVERIFY(describeWorkbook("Sin tabla.", "x").isEmpty());
        QVERIFY(describeWorkbook(markdown, "x").contains("sheet \"Compras\" with 5 rows and 4 columns"));
    }

    void lasFormulas_data() {
        QTest::addColumn<QString>("cell");
        QTest::addColumn<QString>("formula");   // vacía: se queda como texto
        QTest::newRow("suma") << "=SUM(A1:A2)" << "SUM(A1:A2)";
        QTest::newRow("español") << "=SI(A1>0;SUMA(A1;A2);\"no; nada\")" << "IF(A1&gt;0,SUM(A1,A2),&quot;no; nada&quot;)";
        QTest::newRow("moderna") << "=TEXTJOIN(\", \",TRUE,A1:A2)" << "_xlfn.TEXTJOIN(&quot;, &quot;,TRUE,A1:A2)";
        QTest::newRow("moderna, ya marcada") << "=_xlfn.XLOOKUP(A1;A1:A2;B1:B2)" << "_xlfn.XLOOKUP(A1,A1:A2,B1:B2)";
        QTest::newRow("moderna que no se conoce") << "=_xlfn.TEXTSPLIT(A1,\",\")" << "_xlfn.TEXTSPLIT(A1,&quot;,&quot;)";
        QTest::newRow("con dos marcas") << "=SORT(A1:A2)" << "_xlfn._xlws.SORT(A1:A2)";
        QTest::newRow("con dos marcas, ya puestas") << "=_xlfn._xlws.FILTER(A1:A2,B1:B2>0)" << "_xlfn._xlws.FILTER(A1:A2,B1:B2&gt;0)";
        QTest::newRow("solo cuentas") << "=2*3" << "2*3";
        QTest::newRow("texto") << "=\"a\"&\"b\"" << "&quot;a&quot;&amp;&quot;b&quot;";
        QTest::newRow("igual que") << "= igual que" << "";
        QTest::newRow("negativo") << "=A1*-1" << "A1*-1";
        QTest::newRow("a medias") << "=A1+" << "";
        QTest::newRow("comilla abierta") << "=\"hola" << "";
        QTest::newRow("argumento vacío") << "=A1**2" << "";
        QTest::newRow("otro libro") << "=[otro.xlsx]Hoja!A1" << "";
        QTest::newRow("programa") << "=cmd\\|'/c calc'!A0" << "";
        QTest::newRow("una frase") << "= ¿igual?" << "";
    }
    void lasFormulas() {
        QFETCH(QString, cell);
        QFETCH(QString, formula);
        const QString path = m_dir.filePath("formula.xlsx");
        QCOMPARE(writeDocument("xlsx", "f", "| a |b|\n|---|---|\n| " + cell + " | 1 |\n", path), QString());
        detail::OfficePackage package;
        QString why;
        QVERIFY(package.open(path, &why));
        const QString sheet = QString::fromUtf8(package.part("xl/worksheets/sheet1.xml"));
        QVERIFY2(formula.isEmpty() ? !sheet.contains("<f>") : sheet.contains("<f>" + formula + "</f>"), qPrintable(sheet));
    }

    // Lo que se devuelve al modelo en vez de crear el Excel.
    void lasFormulasQueNoValen() {
        const auto problem = [](const QString& rows, const QString& more = {}) {
            return workbookMistakes("## Presupuesto\n\n| Concepto | Enero | Febrero |\n|---|---|---|\n" + rows + more, "x");
        };
        const QString rows = "| Nómina | 2000 | 2000 |\n| Alquiler | 800 | 800 |\n| TOTAL GASTOS | =SUM(B3:B3) | =SUM(C3:C3) |\n";
        // Se resta a sí misma (y lo que hay en cada fila, para corregirla).
        const QString own = problem(rows + "| SALDO | =B4-B5 | =C2-C4 |\n");
        QVERIFY2(own.contains("sheet \"Presupuesto\", B5 (=B4-B5): it depends on its own cell"), qPrintable(own));
        QVERIFY2(own.contains("Rows of \"Presupuesto\": 1 Concepto, 2 Nómina, 3 Alquiler, 4 TOTAL GASTOS, 5 SALDO. Columns: A Concepto, B Enero, C Febrero."), qPrintable(own));
        QVERIFY(!own.contains("C5"));
        QVERIFY(problem("| a | =SUM(B1:B9) | |\n").contains("B2 (=SUM(B1:B9))"));
        QVERIFY(problem("| a | =sum($B:$B) | |\n").contains("own cell"));
        // En círculo por otra hoja; la que solo lo usa no tiene la culpa.
        const QString far = problem("| a | ='Dos hojas'!A2 | =B2 |\n", "\n## Dos hojas\n\n| v |\n|---|\n| =Presupuesto!B2 |\n");
        QVERIFY2(far.contains("B2 (=") && far.contains("\"Dos hojas\", A2") && !far.contains("C2 (="), qPrintable(far));
        QVERIFY(problem("| a | =SUM(B3 | |\n").contains("B2 (=SUM(B3): it is not a formula"));
        QVERIFY(problem("| a | =Nada!B3 | |\n").contains("there is no sheet \"Nada\" (there are: Presupuesto)"));
        // Un rótulo no se resta, y donde no hay tabla no hay nada que sumar.
        const QString label = problem("| a | =B1-C2 | 3 |\n| b | =SUM(E2:E4) | =C2*2 |\n| c | =SUM(C9:C12) | =A2 |\n");
        QVERIFY2(label.contains("B2 (=B1-C2): B1 is the text \"Enero\", not a number.") && label.contains("E2:E4 is outside the table") &&
                     label.contains("C9:C12 is outside the table") && label.count("- sheet") == 3, qPrintable(label));
        // Y las que sí.
        QCOMPARE(problem("| a | =SUM(C1:C90)+C2 | 3 |\n| 2/3/2026 | =A3+1 | |\n| b | =A2&\" x\" | =C3+1 |\n"), QString());
        QCOMPARE(problem(rows + "| SALDO | =B2-B4 | =C2-C4 |\n"), QString());
        QCOMPARE(problem("| a | =LOG10(C2) | 5 |\n| b | =IF(C2>1,\"B3\",B2) | |\n"), QString());
        // Una tabla de operadores no lleva fórmulas, y sale tal cual.
        QCOMPARE(problem("| igual | == | === |\n| flecha | => | =>> |\n| asigna | = | =: |\n| dice | = igual que | => B2 |\n"), QString());
        QString chain = "| día | 0 | 1 |\n";
        for (int i = 3; i < 3000; ++i)
            chain += QStringLiteral("| día | =B%1+C%2 | 1 |\n").arg(i - 1).arg(i);
        QCOMPARE(problem(chain), QString());
    }

    // Un total de euros se ve en euros; contar, no.
    void lasFormulasSiguenASuColumna() {
        const QString path = m_dir.filePath("formatos.xlsx");
        QCOMPARE(writeDocument("xlsx", "f", "| Día | Euros | Parte | Mezcla | N |\n|---|---|---|---|---|\n| 2026-01-02 | 1234,50 € | 12,5% | 3 € | 1 |\n"
                               "| 2026-01-09 | 20 € | 50% | 4 | 2 |\n| =MAX(A2:A3) | **=SUM(B2:B3)** | =AVERAGE(C2:C3) | =SUM(D2:D3) | =SUM(E2:E3) |\n"
                               "| =A3-A2 | =COUNT(B2:B3) | | | |\n", path), QString());
        detail::OfficePackage package;
        QString why;
        QVERIFY(package.open(path, &why));
        const QString sheet = QString::fromUtf8(package.part("xl/worksheets/sheet1.xml")), styles = QString::fromUtf8(package.part("xl/styles.xml"));
        // El formato de una celda, por su estilo.
        const auto format = [&](const QString& cell) {
            const int style = QRegularExpression("<c r=\"" + cell + "\" s=\"(\\d+)\"").match(sheet).captured(1).toInt();
            const QString id = QRegularExpression("<xf numFmtId=\"(\\d+)\"").match(styles.section("<cellXfs", 1).section("<xf ", style + 1, style + 1).prepend("<xf ")).captured(1);
            return QRegularExpression("numFmtId=\"" + id + "\" formatCode=\"([^>]*)\"/>").match(styles).captured(1);
        };
        QCOMPARE(format("B4"), QStringLiteral("#,##0.00\\ &quot;€&quot;"));
        QCOMPARE(format("C4"), QStringLiteral("0.0%"));
        QCOMPARE(format("A4"), QStringLiteral("yyyy\\-mm\\-dd"));
        for (const char* cell : {"D4", "E4", "A5", "B5"})
            QCOMPARE(format(cell), QString());
    }

    // El modelo titula una hoja de una forma y la nombra de otra.
    void laHojaQueQuiereDecir() {
        using hexcore::detail::sheetCalled, hexcore::detail::quotedSheets;
        const QStringList sheets{"Hoja 1 Presupuesto Mensual", "Hoja 2 Gastos", "Notas"};
        for (const char* name : {"Hoja 1: Presupuesto Mensual", "Presupuesto Mensual", "presupuesto", "Hoja 1", "Sheet1"})
            QCOMPARE(sheetCalled(name, sheets), sheets[0]);
        QCOMPARE(sheetCalled("Hoja3", sheets), QStringLiteral("Notas"));
        for (const char* name : {"Hoja", "Otra", "Hoja 9", ""})
            QCOMPARE(sheetCalled(name, sheets), QString());
        QCOMPARE(quotedSheets("SUM('Presupuesto'!B2:B4)+Gastos!A1&\"Gastos!A1\"", sheets),
                 QStringLiteral("SUM('Hoja 1 Presupuesto Mensual'!B2:B4)+'Hoja 2 Gastos'!A1&\"Gastos!A1\""));
        QCOMPARE(quotedSheets("Notas!A1+Otra!B2", sheets), QStringLiteral("Notas!A1+Otra!B2"));
    }

    void lasHojasConEspacios() {
        const QString path = m_dir.filePath("hojas.xlsx");
        const QString markdown = "## Ingresos y gastos\n\n| a |\n|---|\n| 1 |\n\n## L'any\n\n| a |\n|---|\n| 2 |\n\n## Notas\n\n| a | b | c |\n|---|---|---|\n"
                                 "| =COUNTIF(Ingresos y gastos!A2:A4,\">0\") | =L'any!A2+1 | ='Ingresos y gastos'!A2 |\n";
        QCOMPARE(workbookMistakes(markdown, "x"), QString());
        QCOMPARE(writeDocument("xlsx", "x", markdown, path), QString());
        detail::OfficePackage package;
        QString why;
        QVERIFY(package.open(path, &why));
        const QString sheet = QString::fromUtf8(package.part("xl/worksheets/sheet3.xml"));
        QVERIFY2(sheet.contains("<f>COUNTIF('Ingresos y gastos'!A2:A4,") || sheet.contains("<f>COUNTIF(&#39;Ingresos y gastos&#39;!A2:A4,"), qPrintable(sheet));
        QCOMPARE(sheet.count("<f>"), 3);
    }

    // Para mirarlos con otro programa: HEXCORE_DOCUMENTS=<carpeta> deja allí uno,
    // y HEXCORE_OFFICE_FILE=<fichero> enseña lo que se lee de uno de verdad.
    void aMano() {
        const QString folder = qEnvironmentVariable("HEXCORE_DOCUMENTS"), file = qEnvironmentVariable("HEXCORE_OFFICE_FILE");
        if (folder.isEmpty() && file.isEmpty())
            QSKIP("ni HEXCORE_DOCUMENTS ni HEXCORE_OFFICE_FILE están puestos");
        if (!folder.isEmpty())
            QCOMPARE(writeDocument("xlsx", "Muestra", "## Ventas\n\n| Mes | Total | Parte | Precio |\n|---|---|---|---|\n| 2026-01-31 | 1200.5 | 12% | 3,50 € |\n"
                                   "| 2026-02-28 | 800 | 8% | 4 € |\n| **Total** | =SUM(B2:B3) | =SI(B2>B3;\"baja\";\"sube\") | |\n\n## Otra & más\n\n| a | b |\n|---|---|\n"
                                   "| =Ventas!B4*2 | x<y |\n", folder + "/muestra.xlsx"), QString());
        if (!file.isEmpty())
            qInfo().noquote() << read(file).left(6000);
    }
};

QTEST_MAIN(OfficeTest)
#include "test_office.moc"
